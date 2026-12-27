#pragma once

#include <stdbool.h>

typedef enum {
    CUE_STOP,
    CUE_DOWNSTEP,
    CUE_UPSTEP,
} cue_t;

// Serialize capture changes, cue replacement and host notification attempts.
void mute_lock_acquire(void);
void mute_lock_release(void);
void mute_queue_cue(cue_t cue);
bool mute_send_notification(void);
