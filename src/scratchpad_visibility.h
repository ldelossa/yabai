#ifndef SCRATCHPAD_VISIBILITY_H
#define SCRATCHPAD_VISIBILITY_H

#include <stdbool.h>
#include <stddef.h>

#define SCRATCHPAD_VISIBILITY_MAX_WINDOWS 32

enum scratchpad_visibility_backend {
    SCRATCHPAD_VISIBILITY_AUTO,
    SCRATCHPAD_VISIBILITY_SA,
    SCRATCHPAD_VISIBILITY_AX,
};

enum scratchpad_visibility_error {
    SCRATCHPAD_VISIBILITY_OK,
    SCRATCHPAD_VISIBILITY_INVALID,
    SCRATCHPAD_VISIBILITY_READ_FAILED,
    SCRATCHPAD_VISIBILITY_UNSUPPORTED,
    SCRATCHPAD_VISIBILITY_WRITE_FAILED,
    SCRATCHPAD_VISIBILITY_NOT_OBSERVED,
};

struct scratchpad_visibility_ops {
    void *context;
    bool (*read_hidden)(void *, size_t, bool *);
    bool (*can_write)(void *, size_t);
    bool (*write_hidden)(void *, size_t, bool);
    bool reapply;
};

struct scratchpad_visibility_result {
    enum scratchpad_visibility_error error;
    size_t member;
    bool rollback_attempted;
    bool rollback_failed;
    bool all_hidden;
    bool all_visible;
};

// A backend that hid a stack stays responsible for restoring it. AX cannot
// unminimize a window that the SA previously ordered out.
enum scratchpad_visibility_backend scratchpad_visibility_select(enum scratchpad_visibility_backend mode,
    enum scratchpad_visibility_backend pinned, bool all_visible, bool sa_available);
struct scratchpad_visibility_result scratchpad_visibility_apply(const struct scratchpad_visibility_ops *ops,
    size_t count, bool hidden);

#endif
