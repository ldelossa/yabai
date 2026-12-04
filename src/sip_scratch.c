#include "sip_scratch.h"
#include <stdio.h>
#include <string.h>

static bool sip_scratch_same_members(const struct sip_scratch_controller *controller, const struct sip_scratch_member_state *members)
{
    for (size_t i = 0; i < controller->count; ++i) {
        if (!members[i].valid || members[i].wid != controller->before[i].wid ||
            members[i].identity != controller->before[i].identity) return false;
    }
    return true;
}

static uint64_t sip_scratch_current(const struct sip_focus_world *world)
{
    for (size_t i = 0; i < world->display_count; ++i) {
        if (world->displays[i].id == world->active_display) return world->displays[i].visible;
    }
    return 0;
}

static bool sip_scratch_on_target(const struct sip_scratch_controller *controller, const struct sip_scratch_member_state *members)
{
    for (size_t i = 0; i < controller->count; ++i) if (!members[i].sticky && members[i].space != controller->target) return false;
    return true;
}

static void sip_scratch_finish(struct sip_scratch_controller *controller, bool success)
{
    controller->active = false;
    controller->ops.release(controller->ops.context, success);
    sip_focus_completion done = controller->done;
    void *context = controller->done_context;
    controller->done = NULL;
    controller->done_context = NULL;
    if (done) done(context, success, controller->error);
}

static void sip_scratch_fail(struct sip_scratch_controller *controller, const char *reason)
{
    snprintf(controller->error, sizeof(controller->error), "%s", reason);
    bool attempted = false;
    for (size_t i = 0; i < controller->count; ++i) attempted |= controller->attempted[i];
    if (!attempted) {
        if (controller->moved) {
            size_t used = strlen(controller->error);
            snprintf(controller->error + used, sizeof(controller->error) - used, " Placement may be partial; no visibility/focus was committed.");
        }
        sip_scratch_finish(controller, false);
        return;
    }
    controller->phase = SIP_SCRATCH_ROLLBACK;
    uint64_t now = controller->ops.now(controller->ops.context);
    controller->deadline = now > UINT64_MAX - SIP_SCRATCH_ROLLBACK_NS ? UINT64_MAX : now + SIP_SCRATCH_ROLLBACK_NS;
    controller->rollback_observations = 0;
    // A failed setter may still apply; request the original state for it too.
    for (size_t i = controller->count; i-- > 0;) {
        if (controller->attempted[i] && !controller->ops.write(controller->ops.context, i, controller->before[i].hidden)) {
            controller->rollback_rejected = true;
        }
    }
}

static void sip_scratch_issue_visibility(struct sip_scratch_controller *controller, const struct sip_scratch_member_state *members)
{
    // Movement may have taken time: revalidate all capabilities before any visibility write.
    for (size_t i = 0; i < controller->count; ++i) {
        if ((controller->ops.reapply || members[i].hidden != controller->hidden) && !members[i].writable) {
            sip_scratch_fail(controller, "Scratch minimization capability changed before visibility mutation.");
            return;
        }
    }
    controller->phase = SIP_SCRATCH_VISIBILITY;
    for (size_t i = 0; i < controller->count; ++i) {
        if (!controller->ops.reapply && members[i].hidden == controller->hidden) continue;
        controller->attempted[i] = true;
        if (!controller->ops.write(controller->ops.context, i, controller->hidden)) {
            sip_scratch_fail(controller, "Scratch visibility request failed.");
            return;
        }
    }
}

enum sip_scratch_result sip_scratch_begin(struct sip_scratch_controller *controller, const struct sip_scratch_ops *ops,
    size_t count, enum sip_scratch_action action, sip_focus_completion done, void *context)
{
    if (!controller || !ops || controller->active) return SIP_SCRATCH_FAILED;
    controller->error[0] = '\0';
    if (!count || count > SCRATCHPAD_VISIBILITY_MAX_WINDOWS || action < SIP_SCRATCH_SHOW || action > SIP_SCRATCH_TOGGLE ||
        !ops->now || !ops->capture || !ops->move || !ops->write || !ops->commit || !ops->release) {
        snprintf(controller->error, sizeof(controller->error), "Invalid scratch operation/backend.");
        return SIP_SCRATCH_FAILED;
    }
    struct sip_focus_world world = {0};
    struct sip_scratch_member_state members[SCRATCHPAD_VISIBILITY_MAX_WINDOWS] = {0};
    if (!ops->capture(ops->context, &world, members, count) || !world.trusted || !sip_focus_world_valid(&world) || world.mission_control) {
        snprintf(controller->error, sizeof(controller->error), "Cannot inspect scratch identities/desktop; close Mission Control and check Accessibility permission.");
        return SIP_SCRATCH_FAILED;
    }
    uint64_t target = sip_scratch_current(&world);
    bool user_target = false;
    for (size_t i = 0; i < world.space_count; ++i) if (world.spaces[i].id == target) user_target = world.spaces[i].user;
    bool visible_here = true;
    for (size_t i = 0; i < count; ++i) {
        if (!members[i].valid || !members[i].wid || !members[i].identity || !members[i].space) {
            snprintf(controller->error, sizeof(controller->error), "A scratch member's identity, visibility or Space is unavailable.");
            return SIP_SCRATCH_FAILED;
        }
        for (size_t j = 0; j < i; ++j) {
            if (members[j].wid == members[i].wid) {
                snprintf(controller->error, sizeof(controller->error), "Duplicate scratch member identity.");
                return SIP_SCRATCH_FAILED;
            }
        }
        visible_here &= !members[i].hidden && (members[i].sticky || members[i].space == target);
    }
    bool hidden = action == SIP_SCRATCH_HIDE || (action == SIP_SCRATCH_TOGGLE && visible_here);
    if (!hidden && !user_target) {
        snprintf(controller->error, sizeof(controller->error), "Scratch reveal requires an ordinary current desktop.");
        return SIP_SCRATCH_FAILED;
    }
    for (size_t i = 0; i < count; ++i) {
        if ((ops->reapply || members[i].hidden != hidden) && !members[i].writable) {
            snprintf(controller->error, sizeof(controller->error), "A scratch member does not support settable Accessibility minimization.");
            return SIP_SCRATCH_FAILED;
        }
    }
    uint64_t now = ops->now(ops->context);
    if (now > UINT64_MAX - SIP_SCRATCH_TIMEOUT_NS) {
        snprintf(controller->error, sizeof(controller->error), "Monotonic scratch deadline is unavailable.");
        return SIP_SCRATCH_FAILED;
    }
    controller->ops = *ops;
    controller->count = count;
    controller->initial = world;
    memcpy(controller->before, members, count * sizeof(*members));
    memset(controller->attempted, 0, sizeof(controller->attempted));
    controller->target = target;
    controller->hidden = hidden;
    controller->moved = controller->rollback_rejected = false;
    controller->done = done;
    controller->done_context = context;
    controller->deadline = now + SIP_SCRATCH_TIMEOUT_NS;
    controller->active = true;
    ++controller->generation;
    uint32_t move[SCRATCHPAD_VISIBILITY_MAX_WINDOWS];
    size_t moves = 0;
    if (!hidden) {
        for (size_t i = 0; i < count; ++i) if (!members[i].sticky && members[i].space != target) move[moves++] = members[i].wid;
    }
    if (moves) {
        controller->phase = SIP_SCRATCH_MOVING;
        controller->moved = true;
        if (!ops->move(ops->context, target, move, moves)) {
            // No visibility mutation occurred. The wrapper releases immediate failure ownership.
            controller->active = false;
            controller->done = NULL;
            controller->done_context = NULL;
            snprintf(controller->error, sizeof(controller->error), "Unprivileged scratch move dispatch was unavailable or unconfirmed. Check placement; visibility/focus was not requested.");
            return SIP_SCRATCH_FAILED;
        }
    } else {
        // Keep begin non-reentrant: mutation failure becomes bounded rollback,
        // but completion is delivered only by a later observation.
        sip_scratch_issue_visibility(controller, members);
    }
    return SIP_SCRATCH_PENDING;
}

void sip_scratch_observe(struct sip_scratch_controller *controller, uint64_t generation)
{
    if (!controller || !controller->active || generation != controller->generation) return;
    struct sip_focus_world world = {0};
    struct sip_scratch_member_state members[SCRATCHPAD_VISIBILITY_MAX_WINDOWS] = {0};
    bool read = controller->ops.capture(controller->ops.context, &world, members, controller->count);
    uint64_t now = controller->ops.now(controller->ops.context);
    if (controller->phase == SIP_SCRATCH_ROLLBACK) {
        bool original = read;
        for (size_t i = 0; i < controller->count; ++i) {
            if (!controller->attempted[i]) continue;
            original &= members[i].valid && members[i].wid == controller->before[i].wid &&
                        members[i].identity == controller->before[i].identity && members[i].hidden == controller->before[i].hidden;
        }
        controller->rollback_observations = original ? controller->rollback_observations + 1 : 0;
        if (controller->rollback_observations >= 2 || now >= controller->deadline) {
            size_t used = strlen(controller->error);
            snprintf(controller->error + used, sizeof(controller->error) - used, "%s",
                     original && !controller->rollback_rejected ? " Original visibility observed after rollback; delayed app events may require an explicit retry." :
                     " Rollback incomplete or unconfirmed; check members and retry explicitly.");
            sip_scratch_finish(controller, false);
        }
        return;
    }
    const char *issue = NULL;
    if (!read) issue = *world.diagnostic ? world.diagnostic : "Desktop snapshot could not be read.";
    else if (!world.trusted) issue = "Accessibility trust was lost.";
    else if (!sip_focus_topology_equal(&controller->initial, &world)) issue = "Desktop topology changed.";
    else if (world.input != controller->initial.input) issue = "Input changed during the scratch operation.";
    else if (world.active_display != controller->initial.active_display) issue = "Active display changed.";
    else if (sip_scratch_current(&world) != controller->target) issue = "Visible desktop changed.";
    else if (world.mission_control) issue = "Mission Control opened.";
    else if (!sip_scratch_same_members(controller, members)) issue = *world.diagnostic ? world.diagnostic : "Scratch member identity changed.";
    if (issue) {
        sip_scratch_fail(controller, issue);
        return;
    }
    if (now >= controller->deadline) {
        sip_scratch_fail(controller, "Scratch placement or visibility was not observed before timeout.");
        return;
    }
    if (controller->phase == SIP_SCRATCH_MOVING) {
        if (!sip_scratch_on_target(controller, members)) return;
        sip_scratch_issue_visibility(controller, members);
        return;
    }
    if (!controller->hidden && !sip_scratch_on_target(controller, members)) {
        sip_scratch_fail(controller, "Scratch member placement changed before reveal commit.");
        return;
    }
    for (size_t i = 0; i < controller->count; ++i) if (members[i].hidden != controller->hidden) return;
    if (!controller->ops.commit(controller->ops.context, controller->hidden, &world)) {
        sip_scratch_fail(controller, "Scratch state changed during frame/focus commit; completion was not confirmed.");
        return;
    }
    controller->error[0] = '\0';
    sip_scratch_finish(controller, true);
}
