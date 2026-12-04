#include "scratchpad_visibility.h"

enum scratchpad_visibility_backend scratchpad_visibility_select(enum scratchpad_visibility_backend mode,
    enum scratchpad_visibility_backend pinned, bool all_visible, bool sa_available)
{
    if (pinned != SCRATCHPAD_VISIBILITY_AUTO && !all_visible) return pinned;
    if (mode != SCRATCHPAD_VISIBILITY_AUTO) return mode;
    return sa_available ? SCRATCHPAD_VISIBILITY_SA : SCRATCHPAD_VISIBILITY_AX;
}

static void scratchpad_visibility_observe(const struct scratchpad_visibility_ops *ops, size_t count,
    struct scratchpad_visibility_result *result)
{
    result->all_hidden = count != 0;
    result->all_visible = count != 0;
    for (size_t i = 0; i < count; ++i) {
        bool hidden;
        if (!ops->read_hidden(ops->context, i, &hidden)) {
            result->all_hidden = result->all_visible = false;
            return;
        }
        result->all_hidden &= hidden;
        result->all_visible &= !hidden;
    }
}

struct scratchpad_visibility_result scratchpad_visibility_apply(const struct scratchpad_visibility_ops *ops,
    size_t count, bool hidden)
{
    struct scratchpad_visibility_result result = { .error = SCRATCHPAD_VISIBILITY_INVALID };
    if (!ops || !ops->read_hidden || !ops->can_write || !ops->write_hidden ||
        !count || count > SCRATCHPAD_VISIBILITY_MAX_WINDOWS) return result;

    bool before[SCRATCHPAD_VISIBILITY_MAX_WINDOWS];
    bool attempted[SCRATCHPAD_VISIBILITY_MAX_WINDOWS] = {0};
    // Preflight every member before changing any member.
    for (size_t i = 0; i < count; ++i) {
        result.member = i;
        if (!ops->read_hidden(ops->context, i, &before[i])) {
            result.error = SCRATCHPAD_VISIBILITY_READ_FAILED;
            scratchpad_visibility_observe(ops, count, &result);
            return result;
        }
        if ((ops->reapply || before[i] != hidden) && !ops->can_write(ops->context, i)) {
            result.error = SCRATCHPAD_VISIBILITY_UNSUPPORTED;
            scratchpad_visibility_observe(ops, count, &result);
            return result;
        }
    }

    result.error = SCRATCHPAD_VISIBILITY_OK;
    for (size_t i = 0; i < count; ++i) {
        if (!ops->reapply && before[i] == hidden) continue;
        result.member = i;
        // A failed/timed-out setter may still have applied. Roll it back too.
        attempted[i] = true;
        if (!ops->write_hidden(ops->context, i, hidden)) {
            result.error = SCRATCHPAD_VISIBILITY_WRITE_FAILED;
            break;
        }
    }

    if (result.error == SCRATCHPAD_VISIBILITY_OK) {
        for (size_t i = 0; i < count; ++i) {
            bool observed;
            result.member = i;
            if (!ops->read_hidden(ops->context, i, &observed)) {
                result.error = SCRATCHPAD_VISIBILITY_READ_FAILED;
                break;
            }
            if (observed != hidden) {
                result.error = SCRATCHPAD_VISIBILITY_NOT_OBSERVED;
                break;
            }
        }
    }

    if (result.error != SCRATCHPAD_VISIBILITY_OK) {
        for (size_t i = count; i-- > 0;) {
            if (!attempted[i]) continue;
            result.rollback_attempted = true;
            if (!ops->write_hidden(ops->context, i, before[i])) result.rollback_failed = true;
        }
        for (size_t i = 0; i < count; ++i) {
            bool observed;
            if (!ops->read_hidden(ops->context, i, &observed) || observed != before[i]) result.rollback_failed = true;
        }
    }
    scratchpad_visibility_observe(ops, count, &result);
    return result;
}
