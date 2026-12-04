#include "sip_space_focus.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int sip_focus_display_index(const struct sip_focus_world *world, uint32_t did)
{
    for (size_t i = 0; i < world->display_count; ++i) if (world->displays[i].id == did) return (int)i;
    return -1;
}

static int sip_focus_space_index(const struct sip_focus_world *world, uint64_t sid)
{
    for (size_t i = 0; i < world->space_count; ++i) if (world->spaces[i].id == sid) return (int)i;
    return -1;
}

static bool sip_focus_uuid_valid(const char *uuid)
{
    return uuid[0] && memchr(uuid, '\0', SIP_FOCUS_UUID_SIZE);
}

static bool sip_focus_rect_valid(struct sip_focus_rect rect)
{
    return isfinite(rect.x) && isfinite(rect.y) && isfinite(rect.w) && isfinite(rect.h) && rect.w > 0 && rect.h > 0;
}

static bool sip_focus_rect_equal(struct sip_focus_rect a, struct sip_focus_rect b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

const char *sip_focus_world_issue(const struct sip_focus_world *world)
{
    if (!world) return "Missing desktop snapshot.";
    if (!world->display_count || world->display_count > SIP_FOCUS_MAX_DISPLAYS) return "Invalid active display count.";
    if (!world->space_count || world->space_count > SIP_FOCUS_MAX_SPACES) return "Invalid Space count.";
    if (world->provider_count > SIP_FOCUS_MAX_PROVIDERS) return "Too many Mission Control providers.";
    for (size_t i = 0; i < world->provider_count; ++i) {
        if (!world->providers[i]) return "Missing Mission Control provider PID.";
        for (size_t j = 0; j < i; ++j) if (world->providers[j] == world->providers[i]) return "Duplicate Mission Control provider PID.";
    }
    for (size_t i = 0; i < world->display_count; ++i) {
        const struct sip_focus_display *display = &world->displays[i];
        if (!display->id || !sip_focus_uuid_valid(display->uuid)) return "Missing display identity.";
        if (!sip_focus_rect_valid(display->bounds)) return "Invalid display bounds.";
        for (size_t j = 0; j < i; ++j) {
            if (world->displays[j].id == display->id || !strcmp(world->displays[j].uuid, display->uuid)) return "Duplicate display identity.";
        }
        int index = sip_focus_space_index(world, display->visible);
        if (index < 0 || world->spaces[index].display != display->id) return "Visible Space does not match its display.";
    }
    for (size_t i = 0; i < world->space_count; ++i) {
        const struct sip_focus_space *space = &world->spaces[i];
        if (!space->id || space->id > INT64_MAX) return "Invalid numeric Space ID.";
        // On some systems the first desktop has a positive managed ID but an
        // explicitly empty UUID. Track it by ID in the ordered display snapshot.
        if (!memchr(space->uuid, '\0', sizeof(space->uuid))) return "Invalid Space UUID string.";
        if (sip_focus_display_index(world, space->display) < 0) return "Space does not match an active display.";
        for (size_t j = 0; j < i; ++j) {
            if (world->spaces[j].id == space->id ||
                (space->uuid[0] && !strcmp(world->spaces[j].uuid, space->uuid))) return "Duplicate Space identity.";
        }
    }
    return sip_focus_display_index(world, world->active_display) >= 0 ? NULL : "Menu-bar display is not active.";
}

bool sip_focus_world_valid(const struct sip_focus_world *world)
{
    return sip_focus_world_issue(world) == NULL;
}

static const char *sip_focus_capture_issue(const struct sip_focus_world *world, bool captured)
{
    if (!captured && *world->diagnostic) return world->diagnostic;
    if (!world->trusted) return "Yabai is not trusted for Accessibility.";
    if (!captured) return "Desktop snapshot could not be read.";
    return sip_focus_world_issue(world);
}

bool sip_focus_topology_equal(const struct sip_focus_world *a, const struct sip_focus_world *b)
{
    if (!sip_focus_world_valid(a) || !sip_focus_world_valid(b) ||
        a->display_count != b->display_count || a->space_count != b->space_count || a->provider_count != b->provider_count) return false;
    for (size_t i = 0; i < a->provider_count; ++i) if (a->providers[i] != b->providers[i]) return false;
    for (size_t i = 0; i < a->display_count; ++i) {
        if (a->displays[i].id != b->displays[i].id || strcmp(a->displays[i].uuid, b->displays[i].uuid) ||
            !sip_focus_rect_equal(a->displays[i].bounds, b->displays[i].bounds)) return false;
    }
    for (size_t i = 0; i < a->space_count; ++i) {
        if (a->spaces[i].id != b->spaces[i].id || a->spaces[i].display != b->spaces[i].display ||
            a->spaces[i].user != b->spaces[i].user || strcmp(a->spaces[i].uuid, b->spaces[i].uuid)) return false;
    }
    return true;
}

static int sip_mc_child(const struct sip_mc_tree *tree, int parent, const char *identifier, enum sip_mc_role role)
{
    int found = -1;
    for (size_t i = 0; i < tree->count; ++i) {
        if (tree->nodes[i].parent != parent || strcmp(tree->nodes[i].identifier, identifier)) continue;
        if (found >= 0 || tree->nodes[i].role != role) return -2;
        found = (int)i;
    }
    return found;
}

enum sip_mc_probe sip_mc_map_target(const struct sip_mc_tree *tree, const struct sip_focus_world *world,
    uint64_t sid, struct sip_mc_match *match)
{
    if (!tree || !match || !tree->pid || tree->count > SIP_MC_MAX_NODES || !sip_focus_world_valid(world)) return SIP_MC_INVALID;
    int space = sip_focus_space_index(world, sid);
    if (space < 0 || !world->spaces[space].user) return SIP_MC_INVALID;
    uint32_t did = world->spaces[space].display;
    int display = sip_focus_display_index(world, did);
    int group = -1;
    for (size_t i = 0; i < tree->count; ++i) {
        const struct sip_mc_node *node = &tree->nodes[i];
        if (node->parent < -1 || node->parent >= (int)i || !memchr(node->identifier, '\0', sizeof(node->identifier))) return SIP_MC_INVALID;
        if (strcmp(node->identifier, "mc.display")) continue;
        if (node->role != SIP_MC_GROUP) return SIP_MC_INVALID;
        bool matches = node->display == did;
        if (!node->display && node->has_bounds) {
            int count = 0;
            for (size_t j = 0; j < world->display_count; ++j) {
                if (sip_focus_rect_equal(node->bounds, world->displays[j].bounds)) ++count;
            }
            if (count > 1) return SIP_MC_INVALID;
            matches = count == 1 && sip_focus_rect_equal(node->bounds, world->displays[display].bounds);
        }
        if (matches) {
            if (group >= 0) return SIP_MC_INVALID;
            group = (int)i;
        }
    }
    if (group < 0) return SIP_MC_WAIT;
    int spaces = sip_mc_child(tree, group, "mc.spaces", SIP_MC_GROUP);
    if (spaces == -2) return SIP_MC_INVALID;
    if (spaces < 0) return SIP_MC_WAIT;
    int list = sip_mc_child(tree, spaces, "mc.spaces.list", SIP_MC_LIST);
    if (list == -2) return SIP_MC_INVALID;
    if (list < 0) return SIP_MC_WAIT;
    size_t ordinal = 0;
    size_t expected = 0;
    for (size_t i = 0; i < world->space_count; ++i) {
        if (world->spaces[i].display != did) continue;
        if (world->spaces[i].id == sid) ordinal = expected;
        ++expected;
    }
    size_t count = 0;
    size_t button = 0;
    for (size_t i = 0; i < tree->count; ++i) {
        if (tree->nodes[i].parent != list) continue;
        if (tree->nodes[i].role != SIP_MC_BUTTON) return SIP_MC_INVALID;
        if (count == ordinal) button = i;
        ++count;
    }
    if (count != expected) return SIP_MC_WAIT;
    if (!tree->nodes[button].press) return SIP_MC_INVALID;
    *match = (struct sip_mc_match) { (size_t)group, (size_t)list, button, ordinal, count };
    return SIP_MC_READY;
}

static bool sip_focus_arrived(const struct sip_focus_controller *controller, const struct sip_focus_world *world)
{
    int index = sip_focus_space_index(world, controller->sid);
    if (index < 0 || world->active_display != world->spaces[index].display) return false;
    int display = sip_focus_display_index(world, world->active_display);
    return display >= 0 && world->displays[display].visible == controller->sid;
}

static void sip_focus_finish(struct sip_focus_controller *controller, bool success, const char *error, bool cleanup)
{
    char message[sizeof(controller->error)];
    snprintf(message, sizeof(message), "%s", error ? error : "");
    if (!success && cleanup && controller->opened && !controller->ops.cancel(controller->ops.context, &controller->target)) {
        size_t used = strlen(message);
        snprintf(message + used, sizeof(message) - used, " Mission Control may remain open; close it manually.");
    }
    controller->ops.release(controller->ops.context, &controller->target);
    controller->target = (struct sip_focus_target){0};
    controller->active = false;
    snprintf(controller->error, sizeof(controller->error), "%s", message);
    sip_focus_completion done = controller->done;
    void *context = controller->done_context;
    controller->done = NULL;
    controller->done_context = NULL;
    if (done) done(context, success, controller->error);
}

enum sip_focus_result sip_focus_begin_on_display(struct sip_focus_controller *controller, const struct sip_focus_ops *ops,
    uint64_t sid, uint32_t required_display, sip_focus_completion done, void *context)
{
    if (!controller || !ops) return SIP_FOCUS_FAILED;
    if (controller->active) return SIP_FOCUS_FAILED;
    controller->error[0] = '\0';
    if (!ops->now || !ops->capture || !ops->open || !ops->locate || !ops->press || !ops->alive || !ops->cancel || !ops->release) {
        snprintf(controller->error, sizeof(controller->error), "Incomplete workspace backend.");
        return SIP_FOCUS_FAILED;
    }
    struct sip_focus_world world = {0};
    bool captured = ops->capture(ops->context, &world);
    const char *issue = sip_focus_capture_issue(&world, captured);
    if (issue) {
        snprintf(controller->error, sizeof(controller->error), "%s", issue);
        return SIP_FOCUS_FAILED;
    }
    int index = sip_focus_space_index(&world, sid);
    if (index < 0 || !world.spaces[index].user) {
        snprintf(controller->error, sizeof(controller->error), "The selected desktop is unavailable or is a fullscreen Space.");
        return SIP_FOCUS_FAILED;
    }
    if (required_display && world.spaces[index].display != required_display) {
        snprintf(controller->error, sizeof(controller->error), "The selected desktop does not belong to the requested display.");
        return SIP_FOCUS_FAILED;
    }
    controller->sid = sid;
    if (sip_focus_arrived(controller, &world) && !world.mission_control) return SIP_FOCUS_COMPLETE;
    if (world.mission_control) {
        snprintf(controller->error, sizeof(controller->error), "Mission Control is already open; finish that interaction before switching.");
        return SIP_FOCUS_FAILED;
    }
    controller->ops = *ops;
    controller->initial = world;
    controller->pressed = controller->opened = controller->input_after_press = false;
    controller->target = (struct sip_focus_target){0};
    uint64_t now = ops->now(ops->context);
    if (now > UINT64_MAX - SIP_FOCUS_TIMEOUT_NS) {
        snprintf(controller->error, sizeof(controller->error), "Monotonic workspace deadline is unavailable.");
        return SIP_FOCUS_FAILED;
    }
    controller->deadline = now + SIP_FOCUS_TIMEOUT_NS;
    if (!ops->open(ops->context)) {
        snprintf(controller->error, sizeof(controller->error), "Could not request Mission Control.");
        return SIP_FOCUS_FAILED;
    }
    ++controller->generation;
    controller->active = controller->opened = true;
    controller->done = done;
    controller->done_context = context;
    return SIP_FOCUS_PENDING;
}

enum sip_focus_result sip_focus_begin(struct sip_focus_controller *controller, const struct sip_focus_ops *ops,
    uint64_t sid, sip_focus_completion done, void *context)
{
    return sip_focus_begin_on_display(controller, ops, sid, 0, done, context);
}

void sip_focus_observe(struct sip_focus_controller *controller, uint64_t generation)
{
    if (!controller || !controller->active || generation != controller->generation) return;
    struct sip_focus_world world = {0};
    bool captured = controller->ops.capture(controller->ops.context, &world);
    bool deadline_reached = controller->ops.now(controller->ops.context) >= controller->deadline;
    // After AXPress, the selection is already in flight. Input may corrupt a
    // sample or take ownership of Mission Control, but it cannot cancel that press.
    if (controller->pressed && !captured && world.input_raced_capture) {
        controller->input_after_press = true;
        if (deadline_reached) sip_focus_finish(controller, false, "Desktop arrival could not be verified after selection.", false);
        return;
    }
    const char *issue = sip_focus_capture_issue(&world, captured);
    if (issue || !sip_focus_topology_equal(&controller->initial, &world)) {
        sip_focus_finish(controller, false, issue ? issue : "Desktop topology changed during switching.", false);
        return;
    }
    bool input_changed = world.input != controller->initial.input;
    if (controller->pressed) {
        controller->input_after_press |= input_changed;
        if (!controller->ops.alive(controller->ops.context, &controller->target)) {
            sip_focus_finish(controller, false, "Mission Control provider restarted during switching.", false);
        } else if (!deadline_reached && sip_focus_arrived(controller, &world) && !world.mission_control) {
            sip_focus_finish(controller, true, "", false);
        } else if (deadline_reached) {
            sip_focus_finish(controller, false, "Timed out waiting for the requested desktop.",
                             world.mission_control && !controller->input_after_press);
        }
        return;
    }
    if (input_changed) {
        sip_focus_finish(controller, false, "Workspace switch cancelled by user activity.", false);
        return;
    }
    if (deadline_reached) {
        sip_focus_finish(controller, false, "Timed out waiting for the requested desktop.", world.mission_control);
        return;
    }
    for (size_t i = 0; i < world.display_count; ++i) {
        if (world.displays[i].visible != controller->initial.displays[i].visible) {
            sip_focus_finish(controller, false, "The active desktop changed before selection.", false);
            return;
        }
    }
    if (world.active_display != controller->initial.active_display) {
        sip_focus_finish(controller, false, "The active display changed before selection.", false);
        return;
    }
    if (!world.mission_control) return;
    enum sip_mc_probe found = controller->ops.locate(controller->ops.context, &world, controller->sid, &controller->target);
    if (found == SIP_MC_WAIT) return;
    if (found != SIP_MC_READY) {
        sip_focus_finish(controller, false, "Mission Control's desktop controls are unsupported or ambiguous.", true);
        return;
    }
    struct sip_focus_world fresh = {0};
    captured = controller->ops.capture(controller->ops.context, &fresh);
    issue = sip_focus_capture_issue(&fresh, captured);
    if (issue || !sip_focus_topology_equal(&world, &fresh) || fresh.input != world.input || !fresh.mission_control ||
        fresh.active_display != world.active_display) {
        sip_focus_finish(controller, false, issue ? issue : "Desktop state changed before the selection action.", false);
        return;
    }
    for (size_t i = 0; i < fresh.display_count; ++i) {
        if (fresh.displays[i].visible != world.displays[i].visible) {
            sip_focus_finish(controller, false, "Desktop state changed before the selection action.", false);
            return;
        }
    }
    controller->target.input = world.input;
    if (!controller->ops.alive(controller->ops.context, &controller->target) ||
        !controller->ops.press(controller->ops.context, &controller->target)) {
        sip_focus_finish(controller, false, "Mission Control did not accept the desktop selection action.", true);
        return;
    }
    controller->pressed = true;
}
