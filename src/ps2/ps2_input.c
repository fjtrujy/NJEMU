#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <libpad.h>
#include <libmtap.h>
#include <kernel.h>
#include <delaythread.h>
#include <ps2_joystick_driver.h>
#if defined(PS2_EXTERNAL_IRX_IMAGE)
#include <ps2_drivers_img.h>
#endif
#include "common/input_driver.h"
#include "ps2/ps2_input_sample_cache.h"
#include "ps2/ps2_pad_presence.h"
#include "ps2/ps2_pad_packet.h"
#include "ps2/ps2_input_queue.h"

#define PS2_MAX_PORT      2 /* each ps2 has 2 ports */
#define PS2_MAX_SLOT      4 /* maximum - 4 slots in one multitap */
#define MAX_CONTROLLERS   (PS2_MAX_PORT * PS2_MAX_SLOT)
#define PS2_ANALOG_STICKS 2
#define PS2_ANALOG_AXIS   2
#define PS2_BUTTONS       16
#define PS2_TOTAL_AXIS    (PS2_ANALOG_STICKS * PS2_ANALOG_AXIS)
#define PS2_INPUT_SAMPLER_INTERVAL_US 8000
#define PS2_INPUT_SAMPLER_STACK_SIZE  0x2000

struct JoyInfo
{
    uint8_t padBuf[256];
    ps2_input_sample_cache_t sample_cache;
    ps2_input_queue_t queue;
    uint32_t generation;
    bool sampling;
    uint16_t btns;
    uint8_t analog_state[PS2_TOTAL_AXIS];
    uint8_t port;
    uint8_t slot;
    uint8_t analog_mode_configured;
    uint8_t was_ready;
    int8_t rumble_ready;
    int8_t opened;
} __attribute__((aligned(64)));

struct JoyInfo joyInfo[MAX_CONTROLLERS];

typedef struct ps2_input {
	uint8_t mtap_opened[PS2_MAX_PORT];
	int sampler_thread_id;
	void *sampler_stack;
	volatile uint8_t sampler_running;
	volatile uint8_t edge_capture_enabled;
} ps2_input_t;

static uint32_t decodePadButtons(uint16_t pad_buttons)
{
	uint32_t buttons = 0;
	uint32_t pressed = 0xffffu ^ pad_buttons;
	buttons |= (pressed & PAD_UP) ? PLATFORM_PAD_UP : 0;
	buttons |= (pressed & PAD_DOWN) ? PLATFORM_PAD_DOWN : 0;
	buttons |= (pressed & PAD_LEFT) ? PLATFORM_PAD_LEFT : 0;
	buttons |= (pressed & PAD_RIGHT) ? PLATFORM_PAD_RIGHT : 0;
	buttons |= (pressed & PAD_CIRCLE) ? PLATFORM_PAD_B1 : 0;
	buttons |= (pressed & PAD_CROSS) ? PLATFORM_PAD_B2 : 0;
	buttons |= (pressed & PAD_SQUARE) ? PLATFORM_PAD_B3 : 0;
	buttons |= (pressed & PAD_TRIANGLE) ? PLATFORM_PAD_B4 : 0;
	buttons |= (pressed & PAD_L1) ? PLATFORM_PAD_L : 0;
	buttons |= (pressed & PAD_R1) ? PLATFORM_PAD_R : 0;
	buttons |= (pressed & PAD_START) ? PLATFORM_PAD_START : 0;
	buttons |= (pressed & PAD_SELECT) ? PLATFORM_PAD_SELECT : 0;
	return buttons;
}

static void decodePadState(const struct padButtonStatus *pad, input_state_t *out)
{
	input_state_reset(out);
	out->buttons = decodePadButtons(pad->btns);
	if (pad->ljoy_h || pad->ljoy_v || pad->rjoy_h || pad->rjoy_v) {
		out->lx = pad->ljoy_h;
		out->ly = pad->ljoy_v;
		out->axis_flags = INPUT_AXIS_LX | INPUT_AXIS_LY;
	}
}

static bool readJoyInfo(struct JoyInfo *info, input_state_t *sample)
{
	struct padButtonStatus pad = {0};
	int length = padRead(info->port, info->slot, &pad);

	if (!ps2_pad_packet_valid(length,
		offsetof(struct padButtonStatus, btns) + sizeof(pad.btns),
		pad.mode, pad.btns))
		return false;
	decodePadState(&pad, sample);
	return true;
}

/* Called with interrupts disabled. Discard any read in flight across a
 * menu transition, disconnect or slot reuse. */
static void resetJoyInput(struct JoyInfo *info)
{
	info->generation++;
	info->sampling = false;
	ps2_input_queue_reset(&info->queue);
	info->sample_cache.valid = 0;
	info->sample_cache.missed = 0;
}

/* Sole PADMAN reader while gameplay capture is armed. Keep libpad calls
 * outside the short critical section shared with the frame consumer. */
static void ps2_input_sampler(void *arg)
{
	ps2_input_t *ps2 = (ps2_input_t *)arg;

	while (ps2->sampler_running) {
		int index;
		DelayThread(PS2_INPUT_SAMPLER_INTERVAL_US);
		if (!ps2->sampler_running)
			break;
		if (!ps2->edge_capture_enabled)
			continue;
		for (index = 0; index < MAX_CONTROLLERS; index++) {
			struct JoyInfo *info = &joyInfo[index];
			input_state_t sample;
			uint32_t generation = info->generation;
			int state;
			bool valid;

			if (!info->sampling || !info->opened || !info->was_ready)
				continue;
			state = padGetState(info->port, info->slot);
			valid = (state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1)
				&& readJoyInfo(info, &sample);
			DIntr();
			if (ps2->edge_capture_enabled && generation == info->generation) {
				if (state == PAD_STATE_DISCONN || state == PAD_STATE_ERROR ||
					state == PAD_STATE_FINDPAD) {
					resetJoyInput(info);
					info->was_ready = 0;
					info->analog_mode_configured = 0;
				} else if (valid) {
					ps2_input_queue_record(&info->queue, &sample);
				} else {
					info->queue.valid = false;
				}
			}
			EIntr();
		}
	}
	ExitThread();
}

static void ps2_stop_input_sampler(ps2_input_t *ps2)
{
	ps2->sampler_running = 0;
	if (ps2->sampler_thread_id >= 0) {
		TerminateThread(ps2->sampler_thread_id);
		DeleteThread(ps2->sampler_thread_id);
		ps2->sampler_thread_id = -1;
	}
	free(ps2->sampler_stack);
	ps2->sampler_stack = NULL;
}

static void ps2_start_input_sampler(ps2_input_t *ps2)
{
	ee_thread_t thread = {0};
	extern void *_gp;

	ps2->sampler_stack = malloc(PS2_INPUT_SAMPLER_STACK_SIZE);
	if (!ps2->sampler_stack)
		return;
	thread.func = ps2_input_sampler;
	thread.stack = ps2->sampler_stack;
	thread.stack_size = PS2_INPUT_SAMPLER_STACK_SIZE;
	thread.gp_reg = &_gp;
	/* One priority above emulation; periodic short reads avoid long-frame
	 * gaps without continuously occupying the EE. Audio remains unchanged. */
	thread.initial_priority = NJEMU_MAIN_THREAD_PRIORITY - 1;
	ps2->sampler_thread_id = CreateThread(&thread);
	if (ps2->sampler_thread_id < 0)
		goto failed;
	ps2->sampler_running = 1;
	if (StartThread(ps2->sampler_thread_id, ps2) >= 0)
		return;
failed:
	ps2_stop_input_sampler(ps2);
}

static void ps2_set_edge_capture(void *data, bool enabled)
{
	ps2_input_t *ps2 = (ps2_input_t *)data;
	int index;

	if (!ps2)
		return;
	/* Edges captured in menu screens must never replay as game controls. */
	DIntr();
	ps2->edge_capture_enabled = enabled && ps2->sampler_running;
	for (index = 0; index < MAX_CONTROLLERS; index++) {
		struct JoyInfo *info = &joyInfo[index];
		bool seed = ps2->edge_capture_enabled && info->sample_cache.valid;
		resetJoyInput(info);
		/* The first game frame already polled directly. Preserve its held
		 * level until the first worker tick without enqueueing it again. */
		if (seed) {
			info->sampling = true;
			info->queue.latest = info->sample_cache.last_good;
			info->queue.level = input_state_digital_buttons(&info->queue.latest)
				& ~PS2_LIVE_BUTTONS;
			info->queue.valid = true;
		}
	}
	EIntr();
}

static struct JoyInfo *getJoyInfo(uint32_t port, uint32_t slot)
{
	return &joyInfo[port * PS2_MAX_SLOT + slot];
}

static void closeJoyInfo(struct JoyInfo *info)
{
	if (!info->opened)
		return;

	DIntr();
	resetJoyInput(info);
	info->was_ready = 0;
	info->opened = 0;
	EIntr();
	padPortClose(info->port, info->slot);
	info->analog_mode_configured = 0;
}

static void refreshJoyInfo(ps2_input_t *ps2)
{
	uint32_t port;

	for (port = 0; port < PS2_MAX_PORT; port++) {
		uint32_t slot;

		/* mtapPortOpen() can fail when no multitap is present at startup. Retry
		 * it during the periodic refresh so a multitap connected later becomes
		 * discoverable without requiring an emulator restart. */
		if (!ps2->mtap_opened[port])
			ps2->mtap_opened[port] = (mtapPortOpen(port) == 1);

		uint32_t max_slots =
			(ps2->mtap_opened[port] && mtapGetConnection(port) == 1) ?
			PS2_MAX_SLOT : 1;

		for (slot = 0; slot < PS2_MAX_SLOT; slot++) {
			struct JoyInfo *info = getJoyInfo(port, slot);

			if (slot >= max_slots) {
				closeJoyInfo(info);
				continue;
			}

			if (!info->opened) {
				info->port = (uint8_t)port;
				info->slot = (uint8_t)slot;
				if (padPortOpen(port, slot, (void *)info->padBuf) > 0) {
					info->opened = 1;
				}
			}
		}
	}
}

static int32_t joyInfoState(struct JoyInfo *info)
{
	int32_t state;

	if (!info->opened)
		return PAD_STATE_DISCONN;

	state = padGetState(info->port, info->slot);
	if (state == PAD_STATE_DISCONN || state == PAD_STATE_ERROR ||
		state == PAD_STATE_FINDPAD)
	{
		info->analog_mode_configured = 0;
		DIntr();
		resetJoyInput(info);
		info->was_ready = 0;
		EIntr();
	}
	return state;
}

static bool joyInfoReady(struct JoyInfo *info)
{
	int32_t state = joyInfoState(info);
	return state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1;
}

static bool joyInfoSelectable(struct JoyInfo *info)
{
	int32_t state = joyInfoState(info);
	bool ready = state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1;
	return ps2_pad_presence_update(&info->was_ready, info->opened,
		ready, state == PAD_STATE_EXECCMD,
		state == PAD_STATE_DISCONN || state == PAD_STATE_ERROR ||
		state == PAD_STATE_FINDPAD);
}

static bool configureJoyInfoAnalogMode(struct JoyInfo *info)
{
	int modes;
	int mode;
	int32_t state;

	if (info->analog_mode_configured)
		return true;
	if (!joyInfoReady(info))
		return false;
	state = padGetState(info->port, info->slot);

	/* A DualShock can power up in digital mode independently on every port
	 * (and multitap slot). Explicitly enable analog mode for each physical pad
	 * instead of relying on the controller's previous/default mode. */
	modes = padInfoMode(info->port, info->slot, PAD_MODETABLE, -1);
	for (mode = 0; mode < modes; mode++) {
		if (padInfoMode(info->port, info->slot, PAD_MODETABLE, mode) ==
			PAD_TYPE_DUALSHOCK) {
			if (padInfoMode(info->port, info->slot, PAD_MODECURID, 0) ==
				PAD_TYPE_DUALSHOCK) {
				info->analog_mode_configured = 1;
				return true;
			}

			/* A successful mode request is asynchronous. Skip this sample and
			 * wait for PADMAN to become stable again before reading axes. */
			if (padSetMainMode(info->port, info->slot,
				PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK) == 1)
				return false;

			/* Keep buttons usable if the request fails, but leave the mode
			 * unconfigured so a later sample can retry the analog transition. */
			return true;
		}
	}

	/* A newly connected pad can report FINDCTP1 before its mode table is
	 * populated. Retry after it becomes stable instead of caching it as a
	 * digital-only controller too early. */
	if (state == PAD_STATE_STABLE)
		info->analog_mode_configured = 1;
	return true;
}

static uint32_t activeJoyInfoCount(void)
{
	uint32_t count = 0;
	uint32_t slot;

	for (slot = 0; slot < PS2_MAX_SLOT; slot++) {
		uint32_t port;

		for (port = 0; port < PS2_MAX_PORT; port++) {
			struct JoyInfo *info = getJoyInfo(port, slot);
			if (joyInfoSelectable(info))
				count++;
		}
	}

	return count;
}

static struct JoyInfo *getActiveJoyInfo(uint32_t controller)
{
	uint32_t active_index = 0;
	uint32_t slot;

	/* Preserve the physical connector order used by the old backend:
	 * (0,0), (1,0), (0,1), (1,1), ... */
	for (slot = 0; slot < PS2_MAX_SLOT; slot++) {
		uint32_t port;

		for (port = 0; port < PS2_MAX_PORT; port++) {
			struct JoyInfo *info = getJoyInfo(port, slot);
			if (joyInfoSelectable(info)) {
				if (active_index == controller)
					return info;
				active_index++;
			}
		}
	}

	return NULL;
}

static uint32_t ps2_controllerCount(void *data)
{
	ps2_input_t *ps2 = (ps2_input_t *)data;

	if (!ps2)
		return 0;

	return activeJoyInfoCount();
}

static void ps2_refresh(void *data)
{
	ps2_input_t *ps2 = (ps2_input_t *)data;

	if (ps2) {
		refreshJoyInfo(ps2);
	}
}

static void *ps2_init(void)
{
	ps2_input_t *ps2 = (ps2_input_t*)calloc(1, sizeof(ps2_input_t));
	uint32_t port = 0;

	if (ps2 == NULL)
		return NULL;
	ps2->sampler_thread_id = -1;
	/* The ROM browser and loading screens use ordinary polling. The common
	 * frame loop arms capture only once gameplay is actually underway. */
	ps2->edge_capture_enabled = 0;

	if (init_joystick_driver(true) < 0) {
#if defined(PS2_EXTERNAL_IRX_IMAGE)
		ps2_drivers_img_discard_staged();
		ps2_drivers_img_forget_source();
#endif
		free(ps2);
		return NULL;
	}

#if defined(PS2_EXTERNAL_IRX_IMAGE)
	if (ps2_drivers_img_staged_modules() != 0u ||
		ps2_drivers_img_staged_bytes() != 0u) {
		printf("[ps2_drivers] startup left staged modules=%u bytes=%u\n",
			(unsigned int)ps2_drivers_img_staged_modules(),
			(unsigned int)ps2_drivers_img_staged_bytes());
		deinit_joystick_driver(true);
		ps2_drivers_img_discard_staged();
		ps2_drivers_img_forget_source();
		free(ps2);
		return NULL;
	}

	ps2_drivers_img_forget_source();
#endif

	memset(joyInfo, 0, sizeof(joyInfo));

	for (port = 0; port < PS2_MAX_PORT; port++)
		ps2->mtap_opened[port] = (mtapPortOpen(port) == 1);

	refreshJoyInfo(ps2);
	ps2_start_input_sampler(ps2);

	return ps2;
}

static void ps2_free(void *data)
{
	ps2_input_t *ps2 = (ps2_input_t*)data;
	uint32_t i = 0;

	if (ps2 == NULL)
		return;
	ps2_stop_input_sampler(ps2);

	for (i = 0; i < MAX_CONTROLLERS; i++) {
		struct JoyInfo *info = &joyInfo[i];
		closeJoyInfo(info);
	}

	for (i = 0; i < PS2_MAX_PORT; i++) {
		if (ps2->mtap_opened[i])
			mtapPortClose(i);
	}

	deinit_joystick_driver(true);

	free(ps2);
}

static bool ps2_sample(void *data, uint32_t controller, input_state_t *state)
{
	ps2_input_t *ps2 = (ps2_input_t *)data;
	struct JoyInfo *info;
	input_state_t fresh;
	bool ready, valid;

	if (!ps2 || !state)
		return false;
	info = getActiveJoyInfo(controller);
	if (!info)
		return false;

	ready = configureJoyInfoAnalogMode(info);
	if (ps2->edge_capture_enabled) {
		DIntr();
		/* Do not accumulate moves for unused multitap slots. */
		info->sampling = true;
		valid = ps2_input_queue_poll(&info->queue, &info->sample_cache, state);
		EIntr();
#ifdef PS2_INPUT_QUEUE_TRACE
		if (controller == 0) {
			static unsigned frames, presses;
			static uint32_t previous;
			uint32_t buttons = valid ? input_state_digital_buttons(state) : 0;
			presses += (buttons & ~previous & PLATFORM_PAD_B3) != 0;
			previous = buttons;
			if (++frames % 180 == 0) {
				const ps2_input_queue_t *q = &info->queue;
				printf("[ps2_input] frames=%u raw=%u changes=%u queued=%u delivered=%u dropped=%u square=%u\n",
					frames, (unsigned)q->raw_presses, (unsigned)q->captured,
					(unsigned)q->queued, (unsigned)q->delivered,
					(unsigned)q->overflow_drops, presses);
			}
		}
#endif
		return valid;
	}

	/* Menus and systems where the sampler could not start poll directly. */
	valid = ready && readJoyInfo(info, &fresh);
	return ps2_input_sample_cache_update(&info->sample_cache, true,
		valid, &fresh, state);
}

input_driver_t input_ps2 = {
	"ps2",
	ps2_init,
	ps2_free,
	ps2_refresh,
	ps2_controllerCount,
	ps2_sample,
	ps2_set_edge_capture,
	NULL,
};
