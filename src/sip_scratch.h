#ifndef SIP_SCRATCH_H
#define SIP_SCRATCH_H

#include "sip_space_focus.h"
#include "scratchpad_visibility.h"

#define SIP_SCRATCH_TIMEOUT_NS UINT64_C(4000000000)
#define SIP_SCRATCH_ROLLBACK_NS UINT64_C(2000000000)

enum sip_scratch_action { SIP_SCRATCH_SHOW, SIP_SCRATCH_HIDE, SIP_SCRATCH_TOGGLE };
enum sip_scratch_result { SIP_SCRATCH_FAILED = -1, SIP_SCRATCH_PENDING, SIP_SCRATCH_COMPLETE };
enum sip_scratch_phase { SIP_SCRATCH_MOVING, SIP_SCRATCH_VISIBILITY, SIP_SCRATCH_ROLLBACK };
struct sip_scratch_member_state {
    uint32_t wid;
    uint64_t identity, space;
    bool valid, hidden, writable, sticky;
};
struct sip_scratch_ops {
    void *context;
    bool reapply;
    uint64_t (*now)(void *);
    bool (*capture)(void *, struct sip_focus_world *, struct sip_scratch_member_state *, size_t);
    bool (*move)(void *, uint64_t, const uint32_t *, size_t);
    bool (*write)(void *, size_t, bool);
    bool (*commit)(void *, bool, const struct sip_focus_world *);
    void (*release)(void *, bool);
};
struct sip_scratch_controller {
    struct sip_scratch_ops ops;
    struct sip_focus_world initial;
    struct sip_scratch_member_state before[SCRATCHPAD_VISIBILITY_MAX_WINDOWS];
    bool attempted[SCRATCHPAD_VISIBILITY_MAX_WINDOWS];
    size_t count;
    uint64_t target, generation, deadline;
    enum sip_scratch_phase phase;
    bool active, hidden, moved, rollback_rejected;
    unsigned rollback_observations;
    sip_focus_completion done;
    void *done_context;
    char error[384];
};
enum sip_scratch_result sip_scratch_begin(struct sip_scratch_controller *, const struct sip_scratch_ops *, size_t,
    enum sip_scratch_action, sip_focus_completion, void *);
void sip_scratch_observe(struct sip_scratch_controller *, uint64_t generation);

enum sip_scratch_result sip_scratch_request(const char *label, enum sip_scratch_action, sip_focus_completion, void *);
const char *sip_scratch_error(void);
void sip_scratch_tick(uint64_t generation, bool timer);
void sip_scratch_notify(void);
bool sip_scratch_busy(void);

#endif
