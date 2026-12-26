#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Audio capture serializes start, stop, and maintenance in task context.
bool voice_start(void);
void voice_stop(void);
void voice_maintain(int64_t now_us, bool stream_active);
bool voice_is_running(void);

// Called with the capture lock held. Invalidates queued and in-flight Voice work.
void voice_discard(unsigned capture_generation);
void voice_input_ready(void);
size_t voice_read_mono(int16_t *samples, size_t count);
unsigned voice_latency_us(void);

#ifndef ESP_PLATFORM
// Run one feed and fetch cycle with the identity engine and optional interleavings.
void voice_test_step(int64_t now_us, void (*after_read)(void), void (*after_fetch)(void));
void voice_test_fail_start(bool fail);
void voice_test_fail_runtime(void);
#endif
