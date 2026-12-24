#include <assert.h>
#include <string.h>

#include "audio_capture.h"
#include "mic_volume.h"

typedef struct __attribute__((packed)) {
    uint8_t bmRequestType, bRequest, bChannelNumber, bControlSelector;
    union {
        struct { uint8_t bInterface, bEntityID; };
        uint16_t wIndex;
    };
    uint16_t wLength;
} audio_control_request_t;
typedef audio_control_request_t tusb_control_request_t;
typedef struct { uint8_t bCur; } audio_control_cur_1_t;

enum { AUDIO_FU_CTRL_MUTE = 1, AUDIO_FU_CTRL_VOLUME = 2, AUDIO_CS_REQ_CUR = 1 };
#define TU_VERIFY(condition) do { if (!(condition)) return false; } while (0)
#define TU_LOG1(...) ((void)0)

static uint32_t get_mute(void *context)
{
    (void)context;
    return audio_capture_is_muted();
}

static void set_mute(uint32_t muted, void *context)
{
    (void)context;
    audio_capture_set_muted(muted);
}

static struct {
    struct {
        uint32_t (*get_mute_cb)(void *);
        void (*set_mute_cb)(uint32_t, void *);
        void *cb_ctx;
    } user_cfg;
} device = {{get_mute, set_mute, NULL}}, *s_uac_device = &device;

static uint8_t response[8];
static size_t response_length;

static bool tud_audio_buffer_and_schedule_control_xfer(
    uint8_t port, const tusb_control_request_t *request, const void *payload, size_t size)
{
    assert(port == 0 && request->bEntityID == 2);
    assert(size <= sizeof(response));
    memcpy(response, payload, size);
    response_length = size;
    return true;
}

static bool tud_audio_clock_get_request(uint8_t port, const audio_control_request_t *request)
{
    (void)port;
    (void)request;
    assert(false);
    return false;
}

static bool tud_audio_clock_set_request(uint8_t port, const audio_control_request_t *request,
                                       const uint8_t *payload)
{
    (void)payload;
    return tud_audio_clock_get_request(port, request);
}

#include "generated_uac.h"

// Model the USB data stage overwriting only the bytes actually received.
static bool write_control(const tusb_control_request_t *p_request, const uint8_t *data, size_t size)
{
    uint8_t buffer[8] = {0};
    struct {
        uint8_t *ctrl_buf;
        size_t ctrl_buf_sz;
    } _audiod_fct[] = {{buffer, sizeof(buffer)}};
    const size_t func_id = 0;
#include "generated_uac_out.h"
    memcpy(buffer, data, size);
    return tud_audio_set_req_entity_cb(0, p_request, buffer);
}

int main(void)
{
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    const uint8_t expected[] = {18, 0x24, 6, 2, 1, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
#else
    const uint8_t expected[] = {14, 0x24, 6, 2, 1, 15, 0, 0, 0, 0, 0, 0, 0, 0};
#endif
    assert(sizeof(feature_descriptor) == sizeof(expected));
    assert(memcmp(feature_descriptor, expected, sizeof(expected)) == 0);

    const uint8_t one[] = {1};
    const uint8_t zero[] = {0};
    const uint8_t attenuation[] = {0, 0xec};
    const uint8_t full[] = {0, 0};
#if !CONFIG_VOXORB_DIAGNOSTIC_STEREO
    const uint8_t range[] = {1, 0, 0, 0xce, 0, 0, 0, 1};
#endif
    audio_control_request_t mute = {0x21, 1, 0, 1, {.wIndex = 0x0200}, 1};
    audio_control_request_t volume = {0x21, 1, 0, 2, {.wIndex = 0x0200}, 2};
    audio_control_request_t get_volume = {0xa1, 2, 0, 2, {.wIndex = 0x0200}, 8};
    audio_capture_set_muted(false);
    assert(write_control(&mute, one, sizeof(one)));
    assert(audio_capture_is_muted());
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    assert(!write_control(&volume, attenuation, sizeof(attenuation)));
    assert(!tud_audio_get_req_entity_cb(0, &get_volume));
    assert(audio_capture_volume() == 0);
#else
    assert(tud_audio_get_req_entity_cb(0, &get_volume));
    assert(response_length == sizeof(range));
    assert(memcmp(response, range, sizeof(range)) == 0);
    assert(write_control(&volume, attenuation, sizeof(attenuation)));
#endif

    assert(!write_control(&mute, zero, 0));
    assert(!write_control(&volume, full, 1));
    assert(!write_control(&volume, full, 0));
    volume.wLength = 1;
    assert(!write_control(&volume, full, 1));
    volume.wLength = 2;
    volume.bRequest = 2;
    assert(!write_control(&volume, full, sizeof(full)));
    volume.bRequest = 1;
    volume.bChannelNumber = 1;
    assert(!write_control(&volume, full, sizeof(full)));
    mute.bChannelNumber = 1;
    assert(!write_control(&mute, zero, sizeof(zero)));
    mute.bChannelNumber = 2;
    assert(!write_control(&mute, zero, sizeof(zero)));
    mute.bChannelNumber = 0;
    mute.bEntityID = 5;
    assert(!write_control(&mute, zero, sizeof(zero)));
    mute.bEntityID = 2;
    mute.bInterface = 1;
    assert(!write_control(&mute, zero, sizeof(zero)));
    mute.bInterface = 0;
    mute.bmRequestType = 0xa1;
    assert(tud_audio_get_req_entity_cb(0, &mute));
    assert(response_length == 1 && response[0] == 1);

    get_volume.bRequest = 1;
    get_volume.wLength = 2;
    get_volume.bChannelNumber = 1;
    assert(!tud_audio_get_req_entity_cb(0, &get_volume));
    get_volume.bChannelNumber = 0;
#if CONFIG_VOXORB_DIAGNOSTIC_STEREO
    assert(!tud_audio_get_req_entity_cb(0, &get_volume));
    assert(audio_capture_volume() == 0);
#else
    assert(tud_audio_get_req_entity_cb(0, &get_volume));
    assert(response_length == sizeof(attenuation));
    assert(memcmp(response, attenuation, sizeof(attenuation)) == 0);
#endif
    mute.bmRequestType = 0x21;
    assert(write_control(&mute, zero, sizeof(zero)));
    assert(!audio_capture_is_muted());
}
