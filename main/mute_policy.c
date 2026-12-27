#include "mic_mute.h"

#include <stdatomic.h>

#include "audio_capture.h"
#include "mute_platform.h"
#include "settings_store.h"
#include "usb/usb_host.h"

typedef enum {
    WAITING_FOR_HOST,
    HELD_UNTIL_TAP,
    SYNCHRONIZED,
} mute_sync_t;

// Display and CDC readers do not take the lock. Capture owns the actual mute state.
static _Atomic(mute_sync_t) sync_state;
static bool notification_pending;

void mic_mute_wait_for_host(void)
{
    mute_lock_acquire();
    audio_capture_reset_muted();
    sync_state = settings_store_boot_muted() ? HELD_UNTIL_TAP : WAITING_FOR_HOST;
    notification_pending = false;
    mute_queue_cue(CUE_STOP);
    mute_lock_release();
}

bool mic_mute_is_waiting(void)
{
    return sync_state == WAITING_FOR_HOST;
}

static void apply_mute(bool muted, bool play_cue)
{
    if (audio_capture_set_muted(muted) && play_cue) {
        mute_queue_cue(muted ? CUE_DOWNSTEP : CUE_UPSTEP);
    }
    sync_state = SYNCHRONIZED;
}

void mic_mute_set(bool muted)
{
    mute_lock_acquire();
    if (sync_state == HELD_UNTIL_TAP) {
        // A host mute agrees with capture but cannot release the hold.
        if (!muted) {
            notification_pending = true;
        }
    } else {
        apply_mute(muted, !mic_mute_is_waiting());
    }
    mute_lock_release();
}

void mic_mute_toggle(void)
{
    mute_lock_acquire();
    if (usb_host_ready()) {
        apply_mute(!audio_capture_is_muted(), true);
        notification_pending = true;
    }
    mute_lock_release();
}

void mic_mute_notify_host(void)
{
    mute_lock_acquire();
    if (notification_pending && usb_host_ready() && mute_send_notification()) {
        notification_pending = false;
    }
    mute_lock_release();
}
