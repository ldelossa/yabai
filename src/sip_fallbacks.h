#ifndef SIP_FALLBACKS_H
#define SIP_FALLBACKS_H

#include <stdbool.h>
#include <stdint.h>

enum sip_fallback_feature {
    SIP_FEATURE_SPACE_FOCUS,
    SIP_FEATURE_SCRATCH_VISIBILITY,
    SIP_FEATURE_FRAME,
    SIP_FEATURE_SPACE_LIFECYCLE,
    SIP_FEATURE_WINDOW_TRANSFER,
    SIP_FEATURE_WINDOW_OPACITY,
    SIP_FEATURE_WINDOW_LAYER,
    SIP_FEATURE_WINDOW_STICKY,
    SIP_FEATURE_WINDOW_SHADOW,
    SIP_FEATURE_PIP,
    SIP_FEATURE_RELATIVE_ORDER,
    SIP_FEATURE_COUNT,
};

enum sip_fallback_backend {
    SIP_BACKEND_NATIVE,
    SIP_BACKEND_AX,
    SIP_BACKEND_MISSION_CONTROL,
    SIP_BACKEND_UNSUPPORTED,
};

// Initialize before starting the event loop; auto keeps this startup result.
void sip_fallbacks_initialize(bool sip_allows_sa);
bool sip_fallbacks_auto_enabled(void);
bool sip_fallbacks_enabled(void);
uint64_t sip_async_now_ns(void);
enum sip_fallback_backend sip_fallbacks_backend(enum sip_fallback_feature feature);
const char *sip_fallbacks_unsupported_message(void);
float sip_fallbacks_animation_duration(float requested);
// The window-manager owner validates idle/restored state before committing.
void sip_fallbacks_commit(bool enabled);
// Async controllers reserve mode changes until their transaction completes.
void sip_fallbacks_begin_operation(void);
void sip_fallbacks_end_operation(void);
bool sip_fallbacks_busy(void);

#endif
