#ifndef NJEMU_PS2_INPUT_QUEUE_H
#define NJEMU_PS2_INPUT_QUEUE_H

#include "ps2/ps2_input_sample_cache.h"

#define PS2_INPUT_QUEUE_CAPACITY 64
#define PS2_LIVE_BUTTONS (PLATFORM_PAD_START | PLATFORM_PAD_SELECT)

/* A single PADMAN packet is atomic. Keep simultaneous changes together,
 * including the axes that produced a digital direction. */
typedef struct ps2_input_queue {
    input_state_t events[PS2_INPUT_QUEUE_CAPACITY];
    input_state_t latest;
    uint32_t level;
    uint8_t head, count;
    bool valid;
    /* Per-pad diagnostics, cumulative across menu and connection resets. */
    uint32_t raw_presses, captured, queued, delivered, overflow_drops;
} ps2_input_queue_t;

static inline void ps2_input_queue_reset(ps2_input_queue_t *q)
{
    q->head = q->count = 0;
    q->level = 0;
    q->valid = false;
}

static inline void ps2_input_queue_record(ps2_input_queue_t *q,
    const input_state_t *sample)
{
    uint32_t level = input_state_digital_buttons(sample) & ~PS2_LIVE_BUTTONS;
    uint32_t pressed = level & ~q->level;

    q->latest = *sample;
    q->valid = true;
    if (level == q->level)
        return;

    while (pressed) {
        q->raw_presses++;
        pressed &= pressed - 1;
    }
    q->captured++;
    q->level = level;
    if (q->count == PS2_INPUT_QUEUE_CAPACITY) {
        /* After a long stall resync to the current pad instead of playing
         * a second of stale moves or dropping the final release. */
        q->overflow_drops += q->count;
        q->count = 0;
    }
    q->events[(q->head + q->count) % PS2_INPUT_QUEUE_CAPACITY] = *sample;
    q->count++;
    q->queued++;
}

/* Consume at most one change per game poll. A release must occupy a frame
 * even if the same button was already pressed again by the next sample. */
static inline bool ps2_input_queue_poll(ps2_input_queue_t *q,
    ps2_input_sample_cache_t *cache, input_state_t *out)
{
    if (q->count) {
        input_state_t event = q->events[q->head];
        q->head = (q->head + 1) % PS2_INPUT_QUEUE_CAPACITY;
        q->count--;
        q->delivered++;
        event.buttons = (event.buttons & ~PS2_LIVE_BUTTONS) |
            (q->latest.buttons & PS2_LIVE_BUTTONS);
        return ps2_input_sample_cache_update(cache, true, true, &event, out);
    }
    return ps2_input_sample_cache_update(cache, true, q->valid, &q->latest, out);
}

#endif
