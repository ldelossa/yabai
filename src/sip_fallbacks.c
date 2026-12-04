#include "sip_fallbacks.h"
#include <stdatomic.h>
#include <time.h>

static bool g_sip_fallbacks_auto_enabled;
static atomic_bool g_sip_fallbacks_enabled;
static atomic_uint g_sip_fallbacks_operations;

uint64_t sip_async_now_ns(void)
{
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time)) return UINT64_MAX;
    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

void sip_fallbacks_initialize(bool sip_allows_sa)
{
    g_sip_fallbacks_auto_enabled = !sip_allows_sa;
    sip_fallbacks_commit(g_sip_fallbacks_auto_enabled);
}

bool sip_fallbacks_auto_enabled(void)
{
    return g_sip_fallbacks_auto_enabled;
}

bool sip_fallbacks_enabled(void)
{
    return atomic_load_explicit(&g_sip_fallbacks_enabled, memory_order_acquire);
}

void sip_fallbacks_commit(bool enabled)
{
    atomic_store_explicit(&g_sip_fallbacks_enabled, enabled, memory_order_release);
}

void sip_fallbacks_begin_operation(void)
{
    atomic_fetch_add_explicit(&g_sip_fallbacks_operations, 1, memory_order_relaxed);
}

void sip_fallbacks_end_operation(void)
{
    // Controller ownership is serial; a duplicate end must not underflow.
    unsigned pending = atomic_load_explicit(&g_sip_fallbacks_operations, memory_order_relaxed);
    while (pending && !atomic_compare_exchange_weak_explicit(&g_sip_fallbacks_operations,
           &pending, pending - 1, memory_order_relaxed, memory_order_relaxed)) {}
}

bool sip_fallbacks_busy(void)
{
    return atomic_load_explicit(&g_sip_fallbacks_operations, memory_order_relaxed) != 0;
}

enum sip_fallback_backend sip_fallbacks_backend(enum sip_fallback_feature feature)
{
    if (feature < 0 || feature >= SIP_FEATURE_COUNT) return SIP_BACKEND_UNSUPPORTED;
    if (!sip_fallbacks_enabled()) return SIP_BACKEND_NATIVE;
    switch (feature) {
    case SIP_FEATURE_SPACE_FOCUS: return SIP_BACKEND_MISSION_CONTROL;
    case SIP_FEATURE_SCRATCH_VISIBILITY:
    case SIP_FEATURE_FRAME: return SIP_BACKEND_AX;
    default: return SIP_BACKEND_UNSUPPORTED;
    }
}

const char *sip_fallbacks_unsupported_message(void)
{
    return "This operation is unavailable in sip-fallbacks mode; no equivalent verified unprivileged backend is available.";
}

float sip_fallbacks_animation_duration(float requested)
{
    return sip_fallbacks_enabled() ? 0.0f : requested;
}
