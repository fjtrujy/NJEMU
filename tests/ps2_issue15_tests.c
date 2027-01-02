#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdint.h>

#include "common/input_state.h"
#include "ps2/ps2_input_sample_cache.h"
#include "ps2/ps2_pad_presence.h"
#include "ps2/ps2_pad_packet.h"
#include "ps2/ps2_video_filter_policy.h"
#include "ps2/ps2_native_240p_policy.h"
#include "ps2/ps2_input_queue.h"

static void test_single_transport_gap(void)
{
    ps2_input_sample_cache_t cache = {0};
    input_state_t sample = {0};
    input_state_t out = {0};

    sample.buttons = PLATFORM_PAD_B1 | PLATFORM_PAD_RIGHT;
    sample.lx = INPUT_ANALOG_NEUTRAL;
    sample.ly = INPUT_ANALOG_NEUTRAL;
    assert(!ps2_input_sample_cache_update(&cache, true, false, NULL, &out));
    assert(ps2_input_sample_cache_update(&cache, true, true, &sample, &out));
    assert(out.buttons == sample.buttons);
    assert(ps2_input_sample_cache_update(&cache, true, false, NULL, &out));
    assert(out.buttons == sample.buttons);
    assert(!ps2_input_sample_cache_update(&cache, true, false, NULL, &out));
    assert(ps2_input_sample_cache_update(&cache, true, true, &sample, &out));
    sample.buttons = 0;
    assert(ps2_input_sample_cache_update(&cache, true, true, &sample, &out));
    assert(out.buttons == 0);
}

static void test_disconnect_does_not_stick_buttons(void)
{
    ps2_input_sample_cache_t cache = {0};
    input_state_t sample = {0};
    input_state_t out = {0};

    sample.buttons = PLATFORM_PAD_B1;
    assert(ps2_input_sample_cache_update(&cache, true, true, &sample, &out));
    assert(!ps2_input_sample_cache_update(&cache, false, false, NULL, &out));
    assert(!ps2_input_sample_cache_update(&cache, true, false, NULL, &out));
}

static void test_invalid_pad_packet_is_not_all_buttons(void)
{
    ps2_input_sample_cache_t cache = {0};
    input_state_t sample = {0}, output = {0};
    const size_t button_end = 4;

    assert(!ps2_pad_packet_valid(3, button_end, 0x73, 0xffef));
    assert(!ps2_pad_packet_valid(4, button_end, 0, 0xffef));
    assert(!ps2_pad_packet_valid(4, button_end, 0x73, 0));
    assert(ps2_pad_packet_valid(4, button_end, 0x41, 0xffff));
    assert(ps2_pad_packet_valid(4, button_end, 0x73, 0xffef));

    sample.buttons = PLATFORM_PAD_B3 | PLATFORM_PAD_RIGHT;
    assert(ps2_input_sample_cache_update(&cache, true, true, &sample, &output));
    assert(ps2_input_sample_cache_update(&cache, true,
        ps2_pad_packet_valid(4, button_end, 0, 0),
        NULL, &output));
    assert(output.buttons == sample.buttons);
    assert(!ps2_input_sample_cache_update(&cache, true,
        ps2_pad_packet_valid(4, button_end, 0, 0),
        NULL, &output));
    sample.buttons = 0;
    assert(ps2_input_sample_cache_update(&cache, true, true, &sample, &output));
    assert(output.buttons == 0);
}

static void test_pad_command_does_not_change_controller_order(void)
{
    uint8_t port0_ready = 0;
    uint8_t port1_ready = 0;
    uint8_t just_opened = 0;

    /* A controller still configuring cannot displace an established pad. */
    assert(!ps2_pad_presence_update(&just_opened, true, false, true, false));
    assert(ps2_pad_presence_update(&port0_ready, true, true, false, false));
    assert(ps2_pad_presence_update(&port1_ready, true, true, false, false));

    /* The first controller must remain logical P1 while PADMAN is busy. */
    assert(ps2_pad_presence_update(&port0_ready, true, false, true, false));
    assert(ps2_pad_presence_update(&port1_ready, true, true, false, false));
    assert(ps2_pad_presence_update(&port0_ready, true, true, false, false));

    /* A real removal immediately drops it from the active list. */
    assert(!ps2_pad_presence_update(&port0_ready, true, false, false, true));
    assert(!ps2_pad_presence_update(&port0_ready, true, false, true, false));
    assert(ps2_pad_presence_update(&port1_ready, true, true, false, false));
    assert(!ps2_pad_presence_update(&port1_ready, false, false, false, false));

    /* A discovery/reconnect phase is not a harmless command transition. */
    assert(ps2_pad_presence_update(&port0_ready, true, true, false, false));
    assert(!ps2_pad_presence_update(&port0_ready, true, false, false, true));
    assert(!ps2_pad_presence_update(&port0_ready, true, false, true, false));
}

static void test_presentation_filters(void)
{
    /* CPS and Neo Geo in Original Ratio at 240p, 480i and 480p. */
    const int widths[] = {384, 304};
    const int outputs[][2] = {{657, 224}, {657, 448}, {704, 480}};
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 3; ++j) {
            int w = outputs[j][0], h = outputs[j][1];
            assert(!ps2_presentation_uses_bilinear(0, widths[i], 224, w, h));
            assert(ps2_presentation_uses_bilinear(1, widths[i], 224, w, h));
        }
        assert(!ps2_presentation_uses_bilinear(1, widths[i], 224, widths[i], 224));
    }
    assert(!ps2_presentation_uses_bilinear(0, 224, 384, 369, 224));
}

static void test_native_progressive_output(void)
{
    assert(PS2_NATIVE_HEIGHT == 224);
    assert(PS2_CPS_NATIVE_WIDTH == 384);
    assert((PS2_NEOGEO_NATIVE_WIDTH - 304) / 2 == 8);
    assert(PS2_NEOGEO_NATIVE_WIDTH % 64 == 0);
    assert(ps2_is_native_240p(PS2_NATIVE_WIDTH, 224));
    assert(!ps2_is_native_240p(704, 240));
    assert(!ps2_is_native_240p(704, 480));
}

static void record_buttons(ps2_input_queue_t *queue, uint32_t buttons)
{
    input_state_t state = {0};
    state.buttons = buttons;
    ps2_input_queue_record(queue, &state);
}

static uint32_t poll_buttons(ps2_input_queue_t *queue, ps2_input_sample_cache_t *cache)
{
    input_state_t out;
    assert(ps2_input_queue_poll(queue, cache, &out));
    return input_state_digital_buttons(&out);
}

static void test_between_frame_punch_edges(void)
{
    ps2_input_queue_t p1 = {0}, p2 = {0};
    ps2_input_sample_cache_t c1 = {0}, c2 = {0};
    const uint32_t sequence[] = {
        PLATFORM_PAD_B1, 0, PLATFORM_PAD_B1, 0,
        PLATFORM_PAD_B3, 0, PLATFORM_PAD_B2, 0,
        PLATFORM_PAD_DOWN, PLATFORM_PAD_DOWN | PLATFORM_PAD_RIGHT,
        PLATFORM_PAD_RIGHT, PLATFORM_PAD_RIGHT | PLATFORM_PAD_B1, 0,
        PLATFORM_PAD_B3 | PLATFORM_PAD_B4, 0
    };
    unsigned i, n = sizeof(sequence) / sizeof(sequence[0]);

    /* Stall the consumer for the entire sequence. Duplicate reads must
     * neither add frames nor merge separate taps into a chord. */
    record_buttons(&p2, 0);
    for (i = 0; i < n; i++) {
        record_buttons(&p1, sequence[i]);
        record_buttons(&p1, sequence[i]);
    }
    assert(poll_buttons(&p2, &c2) == 0);
    for (i = 0; i < n; i++)
        assert(poll_buttons(&p1, &c1) == sequence[i]);
    assert(p1.raw_presses == 9);
    assert(p1.captured == n && p1.queued == n && p1.delivered == n);
    assert(poll_buttons(&p1, &c1) == 0);

    /* A short release between two held frames separates repeated punches. */
    record_buttons(&p1, PLATFORM_PAD_B1);
    assert(poll_buttons(&p1, &c1) == PLATFORM_PAD_B1);
    record_buttons(&p1, 0);
    record_buttons(&p1, PLATFORM_PAD_B1);
    assert(poll_buttons(&p1, &c1) == 0);
    assert(poll_buttons(&p1, &c1) == PLATFORM_PAD_B1);
    assert(poll_buttons(&p1, &c1) == PLATFORM_PAD_B1);
}

static void test_queue_lifecycle(void)
{
    ps2_input_queue_t q = {0};
    ps2_input_sample_cache_t cache = {0};
    input_state_t out;
    input_state_t stick = {0};
    unsigned i;

    record_buttons(&q, PLATFORM_PAD_START | PLATFORM_PAD_B3);
    record_buttons(&q, PLATFORM_PAD_SELECT);
    assert(poll_buttons(&q, &cache) == (PLATFORM_PAD_SELECT | PLATFORM_PAD_B3));
    record_buttons(&q, 0);
    assert(poll_buttons(&q, &cache) == 0);
    assert(q.count == 0);

    stick.axis_flags = INPUT_AXIS_LX;
    stick.lx = INPUT_ANALOG_LOW_THRESHOLD;
    ps2_input_queue_record(&q, &stick);
    stick.lx = INPUT_ANALOG_NEUTRAL;
    ps2_input_queue_record(&q, &stick);
    q.valid = false;
    assert(poll_buttons(&q, &cache) == PLATFORM_PAD_LEFT);
    assert(poll_buttons(&q, &cache) == 0);
    assert(poll_buttons(&q, &cache) == 0);
    assert(!ps2_input_queue_poll(&q, &cache, &out));

    record_buttons(&q, PLATFORM_PAD_RIGHT);
    ps2_input_queue_reset(&q);
    record_buttons(&q, 0);
    assert(poll_buttons(&q, &cache) == 0);

    /* Wrap the ring, then overflow with a release and resynchronize. */
    for (i = 0; i < 3 * PS2_INPUT_QUEUE_CAPACITY; i++) {
        uint32_t level = i % 2 ? PLATFORM_PAD_B2 : PLATFORM_PAD_B1;
        record_buttons(&q, level);
        if (i < 2 * PS2_INPUT_QUEUE_CAPACITY)
            assert(poll_buttons(&q, &cache) == level);
    }
    assert(q.count == PS2_INPUT_QUEUE_CAPACITY);
    record_buttons(&q, 0);
    assert(q.overflow_drops == PS2_INPUT_QUEUE_CAPACITY);
    assert(poll_buttons(&q, &cache) == 0);
    assert(q.count == 0);
}

int main(void)
{
    test_single_transport_gap();
    test_disconnect_does_not_stick_buttons();
    test_invalid_pad_packet_is_not_all_buttons();
    test_pad_command_does_not_change_controller_order();
    test_presentation_filters();
    test_native_progressive_output();
    test_between_frame_punch_edges();
    test_queue_lifecycle();
    return 0;
}
