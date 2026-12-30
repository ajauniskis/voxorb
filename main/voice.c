#include "voice.h"

#include <stdatomic.h>

#ifdef ESP_PLATFORM
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "voxorb_voice";
static portMUX_TYPE voice_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t feed_worker;
#else
static atomic_flag voice_lock = ATOMIC_FLAG_INIT;
#endif

enum {
    // Drain AFE bursts ahead of the priority-5 capture and USB workers.
    VOICE_WORKER_PRIORITY = 6,
    VOICE_STALL_US = 500000,
    VOICE_FEED_LIMIT = 1024,
    CAPTURE_BATCH = 48,
};

typedef struct {
    const int16_t *samples;
    size_t count;
    bool failed;
} voice_result_t;

// Engine resources and worker lifetimes change only in the serialized control path.
static bool engine_open(void);
static bool engine_start_workers(void);
static bool engine_stop(void);
static bool engine_reset(void);
static void engine_feed(void);
static voice_result_t engine_fetch(void);
static size_t read_capture(audio_capture_frame_t *frames, size_t count, unsigned generation);
static void report_failure(const char *reason);

static atomic_bool running;
static atomic_uint latency_us;
static int16_t *feed_buffer;
static unsigned feed_chunk;
static unsigned generation;
static unsigned engine_generation;
static bool fetch_in_flight;

static unsigned pending_samples;
static int32_t slot_sum;
static unsigned slot_frames;
static int16_t output[AUDIO_CAPTURE_CAPACITY];
static unsigned output_read;
static unsigned output_write;
static bool output_primed;
static unsigned output_start_frames;
static int16_t last_16k;
static bool have_last_16k;
static int64_t last_fetch_us;
static bool watching_stream;
static int64_t watch_started_us;
static int64_t feed_stamps[8];
static unsigned stamp_read;
static unsigned stamp_write;

static void lock_voice(void)
{
#ifdef ESP_PLATFORM
    portENTER_CRITICAL(&voice_lock);
#else
    while (atomic_flag_test_and_set_explicit(&voice_lock, memory_order_acquire)) {}
#endif
}

static void unlock_voice(void)
{
#ifdef ESP_PLATFORM
    portEXIT_CRITICAL(&voice_lock);
#else
    atomic_flag_clear_explicit(&voice_lock, memory_order_release);
#endif
}

bool voice_is_running(void)
{
    return atomic_load_explicit(&running, memory_order_acquire);
}

static void clear_queues(void)
{
    pending_samples = 0;
    slot_frames = 0;
    slot_sum = 0;
    output_read = output_write = 0;
    output_primed = false;
    have_last_16k = false;
    stamp_read = stamp_write = 0;
    last_fetch_us = 0;
    watching_stream = false;
    atomic_store_explicit(&latency_us, 0, memory_order_relaxed);
}

void voice_discard(unsigned capture_generation)
{
    lock_voice();
    generation = capture_generation;
    clear_queues();
    unlock_voice();
}

void voice_input_ready(void)
{
#ifdef ESP_PLATFORM
    lock_voice();
    if (feed_worker) {
        xTaskNotifyGive(feed_worker);
    }
    unlock_voice();
#endif
}

static unsigned queue_output(int16_t sample)
{
    if (output_write - output_read >= AUDIO_CAPTURE_CAPACITY) {
        return 1;
    }
    output[output_write++ % AUDIO_CAPTURE_CAPACITY] = sample;
    return 0;
}

static unsigned upsample(int16_t sample)
{
    const int16_t previous = have_last_16k ? last_16k : sample;
    const int32_t delta = (int32_t)sample - previous;
    unsigned dropped = queue_output(previous);
    dropped += queue_output(previous + delta / 3);
    dropped += queue_output(previous + 2 * delta / 3);
    have_last_16k = true;
    last_16k = sample;
    return dropped;
}

// Let any old fetch finish before resetting the engine. New fetches wait
// until the feed worker has brought the engine to the current generation.
static bool prepare_feed(unsigned *epoch, size_t *frames, bool *reset)
{
    lock_voice();
    *epoch = generation;
    *frames = (feed_chunk - pending_samples) * 3 - slot_frames;
    *reset = engine_generation != generation;
    const bool waiting = *reset && fetch_in_flight;
    unlock_voice();
    return !waiting;
}

static bool reset_for_generation(unsigned epoch)
{
    const bool reset = engine_reset();
    lock_voice();
    const bool current = epoch == generation;
    if (reset) {
        engine_generation = epoch;
    } else if (current) {
        atomic_store_explicit(&running, false, memory_order_release);
    }
    unlock_voice();
    if (!reset && current) {
        report_failure("Voice engine reset failed");
    }
    return reset && current;
}

static bool feed_once(int64_t now_us)
{
    audio_capture_frame_t frames[CAPTURE_BATCH];
    unsigned epoch;
    size_t limit;
    bool reset;
    if (!prepare_feed(&epoch, &limit, &reset)) {
        return false;
    }
    const size_t count = read_capture(frames, limit < CAPTURE_BATCH ? limit : CAPTURE_BATCH, epoch);
    // Recreate the engine once fresh input arrives. Closed or muted capture
    // can go through several generations without feeding any samples.
    if (!count || (reset && !reset_for_generation(epoch))) {
        return false;
    }
    lock_voice();
    if (epoch != generation || !voice_is_running()) {
        unlock_voice();
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        slot_sum += frames[i].pcm[0];
        if (++slot_frames == 3) {
            feed_buffer[pending_samples++] = slot_sum / 3;
            slot_frames = 0;
            slot_sum = 0;
        }
    }
    const bool complete = pending_samples == feed_chunk;
    if (complete) {
        pending_samples = 0;
        if (stamp_write - stamp_read < sizeof(feed_stamps) / sizeof(feed_stamps[0])) {
            feed_stamps[stamp_write++ % (sizeof(feed_stamps) / sizeof(feed_stamps[0]))] = now_us;
        }
    }
    unlock_voice();
    if (complete) {
        engine_feed();
    }
    return true;
}

static bool fetch_once(int64_t now_us)
{
    lock_voice();
    const unsigned epoch = engine_generation;
    if (epoch != generation || !voice_is_running()) {
        unlock_voice();
        return false;
    }
    fetch_in_flight = true;
    unlock_voice();

    const voice_result_t result = engine_fetch();
#ifdef ESP_PLATFORM
    now_us = esp_timer_get_time();
#endif
    lock_voice();
    fetch_in_flight = false;
    if (epoch != generation || !voice_is_running()) {
        unlock_voice();
        return true;
    }
    if (result.failed) {
        atomic_store_explicit(&running, false, memory_order_release);
        unlock_voice();
        report_failure("Voice fetch failed");
        return false;
    }
    if (!result.count) {
        unlock_voice();
        return true;
    }

    last_fetch_us = now_us;
    if (stamp_read != stamp_write) {
        const int64_t started = feed_stamps[stamp_read++ % (sizeof(feed_stamps) / sizeof(feed_stamps[0]))];
        if (now_us > started) {
            atomic_store_explicit(&latency_us, (unsigned)(now_us - started), memory_order_relaxed);
        }
    }
    unsigned dropped = 0;
    for (size_t i = 0; i < result.count; ++i) {
        dropped += upsample(result.samples[i]);
    }
    unlock_voice();
    if (dropped) {
        audio_capture_note_voice_overrun(dropped);
    }
    return true;
}

bool voice_start(void)
{
    if (voice_is_running()) {
        return true;
    }
    if (!engine_stop() || !engine_open()) {
        return false;
    }

    lock_voice();
    clear_queues();
    engine_generation = generation;
    atomic_store_explicit(&running, true, memory_order_release);
    unlock_voice();
    if (!engine_start_workers()) {
        voice_stop();
        return false;
    }
    return true;
}

void voice_stop(void)
{
    atomic_store_explicit(&running, false, memory_order_release);
    if (engine_stop()) {
        lock_voice();
        clear_queues();
        unlock_voice();
    }
}

void voice_maintain(int64_t now_us, bool stream_active)
{
    if (voice_is_running()) {
        lock_voice();
        if (stream_active && !watching_stream) {
            watch_started_us = now_us;
        }
        watching_stream = stream_active;
        const int64_t since = last_fetch_us > watch_started_us ? last_fetch_us : watch_started_us;
        const bool stalled = stream_active && now_us - since > VOICE_STALL_US;
        if (stalled) {
            atomic_store_explicit(&running, false, memory_order_release);
        }
        unlock_voice();
        if (stalled) {
            report_failure("Voice pipeline stalled");
        }
    }
    if (!voice_is_running() && feed_buffer) {
        voice_stop();
    }
}

size_t voice_read_mono(int16_t *samples, size_t count)
{
    size_t copied = 0;
    lock_voice();
    if (voice_is_running()) {
        if (output_write - output_read >= output_start_frames) {
            output_primed = true;
        }
        while (output_primed && copied < count && output_read != output_write) {
            samples[copied++] = output[output_read++ % AUDIO_CAPTURE_CAPACITY];
        }
    }
    unlock_voice();
    for (size_t i = copied; i < count; ++i) {
        samples[i] = 0;
    }
    return copied;
}

unsigned voice_latency_us(void)
{
    return voice_is_running() ? atomic_load_explicit(&latency_us, memory_order_relaxed) : 0;
}

#ifdef ESP_PLATFORM
static const esp_afe_sr_iface_t *afe;
static esp_afe_sr_data_t *afe_data;
static SemaphoreHandle_t feed_done;
static SemaphoreHandle_t fetch_done;

static size_t read_capture(audio_capture_frame_t *frames, size_t count, unsigned epoch)
{
    return audio_capture_read_voice(frames, count, epoch);
}

static void engine_feed(void)
{
    afe->feed(afe_data, feed_buffer);
}

static voice_result_t engine_fetch(void)
{
    const afe_fetch_result_t *result = afe->fetch_with_delay(afe_data, pdMS_TO_TICKS(10));
    if (!result || result->data_size <= 0) {
        return (voice_result_t){0};
    }
    return (voice_result_t){
        .samples = result->data,
        .count = (size_t)result->data_size / sizeof(int16_t),
        .failed = result->ret_value == ESP_FAIL,
    };
}

static void report_failure(const char *reason)
{
    ESP_LOGE(TAG, "%s", reason);
}

static void feed_task(void *arg)
{
    const SemaphoreHandle_t done = arg;
    lock_voice();
    feed_worker = xTaskGetCurrentTaskHandle();
    unlock_voice();
    while (voice_is_running()) {
        if (!feed_once(esp_timer_get_time())) {
            ulTaskNotifyTake(pdTRUE, 1);
        }
    }
    lock_voice();
    feed_worker = NULL;
    unlock_voice();
    xSemaphoreGive(done);
    vTaskDelete(NULL);
}

static void fetch_task(void *arg)
{
    const SemaphoreHandle_t done = arg;
    while (voice_is_running()) {
        if (!fetch_once(0)) {
            vTaskDelay(1);
        }
    }
    xSemaphoreGive(done);
    vTaskDelete(NULL);
}

static bool start_worker(TaskFunction_t work, const char *name, unsigned stack, SemaphoreHandle_t *done)
{
    *done = xSemaphoreCreateBinary();
    if (!*done) {
        return false;
    }
    if (xTaskCreate(work, name, stack, *done, VOICE_WORKER_PRIORITY, NULL) != pdPASS) {
        vSemaphoreDelete(*done);
        *done = NULL;
        return false;
    }
    return true;
}

static bool engine_start_workers(void)
{
    if (!start_worker(feed_task, "voice_feed", 4096, &feed_done) ||
        !start_worker(fetch_task, "voice_fetch", 8192, &fetch_done)) {
        report_failure("Voice task startup failed");
        return false;
    }
    return true;
}

static bool join_worker(SemaphoreHandle_t *done)
{
    if (!*done) {
        return true;
    }
    if (xSemaphoreTake(*done, pdMS_TO_TICKS(500)) != pdTRUE) {
        return false;
    }
    vSemaphoreDelete(*done);
    *done = NULL;
    return true;
}

static void destroy_afe(void)
{
    if (afe_data) {
        afe->destroy(afe_data);
        afe_data = NULL;
    }
    afe = NULL;
}

static bool engine_stop(void)
{
    if (!join_worker(&feed_done) || !join_worker(&fetch_done)) {
        report_failure("Voice tasks did not stop");
        return false;
    }
    destroy_afe();
    heap_caps_free(feed_buffer);
    feed_buffer = NULL;
    return true;
}

static bool create_afe(void)
{
    afe_config_t *config = afe_config_init("M", NULL, AFE_TYPE_FD, AFE_MODE_HIGH_PERF);
    if (!config) {
        report_failure("AFE configuration failed");
        return false;
    }
    config->aec_init = false;
    config->afe_perferred_priority = VOICE_WORKER_PRIORITY;
    config->se_init = false;
    config->vad_init = false;
    config->wakenet_init = false;
    config->ns_init = true;
    config->afe_ns_mode = AFE_NS_MODE_WEBRTC;
    config->agc_init = false;
    config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;

    afe = esp_afe_handle_from_config(config);
    afe_data = afe ? afe->create_from_config(config) : NULL;
    afe_config_free(config);
    if (!afe_data) {
        report_failure("AFE create failed");
        return false;
    }
    return true;
}

static bool engine_reset(void)
{
    // ESP-SR's reset_buffer clears the ring buffers. A fresh AFE also
    // clears the noise suppressor's history before the first new frame.
    destroy_afe();
    return create_afe() && afe->get_feed_chunksize(afe_data) == (int)feed_chunk &&
           afe->get_feed_channel_num(afe_data) == 1;
}

static bool engine_open(void)
{
    if (!create_afe()) {
        return false;
    }
    const int chunk = afe->get_feed_chunksize(afe_data);
    if (chunk > 0 && chunk <= VOICE_FEED_LIMIT && afe->get_feed_channel_num(afe_data) == 1) {
        feed_chunk = (unsigned)chunk;
        // Reserve 10 ms beyond one upsampled chunk for jitter between AFE bursts.
        output_start_frames = feed_chunk * 3 + AUDIO_CAPTURE_SAMPLE_RATE / 100;
        feed_buffer = heap_caps_malloc(feed_chunk * sizeof(*feed_buffer), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!feed_buffer) {
        report_failure("Voice feed buffer unavailable");
        engine_stop();
        return false;
    }
    return true;
}
#else
// The native adapter runs the real workers' steps, with identity noise suppression.
static bool fail_start;
static bool fail_runtime;
static bool fail_reset;
static int16_t feed_sample;
static int16_t engine_sample;
static bool engine_has_sample;
static void (*after_read_hook)(void);
static void (*after_fetch_hook)(void);

static bool engine_open(void)
{
    if (fail_start) {
        return false;
    }
    feed_chunk = 1;
    output_start_frames = 3;
    feed_buffer = &feed_sample;
    return true;
}

static bool engine_start_workers(void)
{
    return true;
}

static bool engine_reset(void)
{
    engine_has_sample = false;
    const bool success = !fail_reset;
    fail_reset = false;
    return success;
}

static bool engine_stop(void)
{
    engine_reset();
    feed_buffer = NULL;
    return true;
}

static size_t read_capture(audio_capture_frame_t *frames, size_t count, unsigned epoch)
{
    const size_t copied = audio_capture_read_voice(frames, count, epoch);
    if (after_read_hook) {
        after_read_hook();
    }
    return copied;
}

static void engine_feed(void)
{
    engine_sample = feed_sample;
    engine_has_sample = true;
}

static voice_result_t engine_fetch(void)
{
    const voice_result_t result = {
        .samples = &engine_sample,
        .count = engine_has_sample ? 1 : 0,
        .failed = fail_runtime,
    };
    engine_has_sample = false;
    fail_runtime = false;
    if (after_fetch_hook) {
        after_fetch_hook();
    }
    return result;
}

static void report_failure(const char *reason)
{
    (void)reason;
}

void voice_test_step(int64_t now_us, void (*after_read)(void), void (*after_fetch)(void))
{
    if (voice_is_running()) {
        after_read_hook = after_read;
        after_fetch_hook = after_fetch;
        feed_once(now_us);
        fetch_once(now_us);
        after_read_hook = after_fetch_hook = NULL;
    }
}

void voice_test_fail_start(bool fail)
{
    fail_start = fail;
}

void voice_test_fail_runtime(void)
{
    fail_runtime = true;
}

void voice_test_fail_reset(void)
{
    fail_reset = true;
}
#endif
