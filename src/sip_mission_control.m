#include "sip_space_focus.h"

extern struct event_loop g_event_loop;
extern int g_connection;

struct sip_native_context { bool requested; uint64_t capture_input; };
struct sip_native_failure { const char *reason; AXError status; };
struct sip_native_tree {
    struct sip_mc_tree model;
    AXUIElementRef refs[SIP_MC_MAX_NODES];
    NSRunningApplication *application;
    bool visible;
    uint64_t deadline;
    struct sip_native_failure failure;
};
struct sip_native_selection {
    struct sip_native_tree *tree;
    struct sip_mc_match match;
};
static struct sip_native_context g_sip_native_context;

static uint64_t sip_native_now(void *context)
{
    (void)context;
    return sip_async_now_ns();
}

static uint64_t sip_native_input(void)
{
    // Count intervention, not the initiating shortcut's key/button release.
    return (uint64_t)CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventKeyDown) +
           CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventLeftMouseDown) +
           CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventRightMouseDown) +
           CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventOtherMouseDown) +
           CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventLeftMouseDragged) +
           CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, kCGEventRightMouseDragged);
}

static bool sip_native_string(CFTypeRef value, char *buffer, size_t size)
{
    return value && CFGetTypeID(value) == CFStringGetTypeID() &&
           CFStringGetCString((CFStringRef)value, buffer, (CFIndex)size, kCFStringEncodingUTF8);
}

static CFTypeRef sip_native_attribute(AXUIElementRef ref, CFStringRef name)
{
    CFTypeRef value = NULL;
    if (AXUIElementCopyAttributeValue(ref, name, &value) == kAXErrorSuccess) return value;
    if (value) CFRelease(value);
    return NULL;
}

static bool sip_native_children(AXUIElementRef ref, CFArrayRef *children, AXError *status)
{
    *children = NULL;
    CFTypeRef value = NULL;
    AXError error = AXUIElementCopyAttributeValue(ref, kAXChildrenAttribute, &value);
    if (status) *status = error;
    if (error == kAXErrorNoValue || error == kAXErrorAttributeUnsupported) {
        if (value) CFRelease(value);
        return true;
    }
    if (error != kAXErrorSuccess || !value || CFGetTypeID(value) != CFArrayGetTypeID()) {
        if (value) CFRelease(value);
        return false;
    }
    *children = (CFArrayRef)value;
    return true;
}

static bool sip_native_action(AXUIElementRef ref, CFStringRef action)
{
    CFArrayRef actions = NULL;
    if (AXUIElementCopyActionNames(ref, &actions) != kAXErrorSuccess || !actions) return false;
    bool supported = CFArrayContainsValue(actions, CFRangeMake(0, CFArrayGetCount(actions)), action);
    CFRelease(actions);
    return supported;
}

static void sip_native_tree_free(struct sip_native_tree *tree)
{
    if (!tree) return;
    for (size_t i = 0; i < tree->model.count; ++i) if (tree->refs[i]) CFRelease(tree->refs[i]);
    [tree->application release];
    free(tree);
}

static int sip_native_node(struct sip_native_tree *tree, AXUIElementRef ref, int parent, const char *identifier)
{
    if (sip_native_now(NULL) >= tree->deadline) tree->failure.reason = "scan timed out";
    else if (tree->model.count >= SIP_MC_MAX_NODES) tree->failure.reason = "node limit";
    else if (!ref || CFGetTypeID(ref) != AXUIElementGetTypeID()) tree->failure.reason = "invalid element";
    if (tree->failure.reason) return -1;
    AXUIElementSetMessagingTimeout(ref, 0.03f);
    size_t index = tree->model.count++;
    struct sip_mc_node *node = &tree->model.nodes[index];
    tree->refs[index] = (AXUIElementRef)CFRetain(ref);
    node->parent = parent;
    snprintf(node->identifier, sizeof(node->identifier), "%s", identifier);
    CFTypeRef value = sip_native_attribute(ref, kAXRoleAttribute);
    if (value) {
        if (CFEqual(value, kAXGroupRole)) node->role = SIP_MC_GROUP;
        else if (CFEqual(value, kAXListRole)) node->role = SIP_MC_LIST;
        else if (CFEqual(value, kAXButtonRole)) node->role = SIP_MC_BUTTON;
        CFRelease(value);
    }
    if (!strcmp(identifier, "mc.display")) {
        value = sip_native_attribute(ref, CFSTR("AXDisplayID"));
        if (value) {
            if (CFGetTypeID(value) == CFNumberGetTypeID()) CFNumberGetValue(value, kCFNumberSInt32Type, &node->display);
            CFRelease(value);
        }
        CGPoint point;
        CGSize size;
        CFTypeRef position = sip_native_attribute(ref, kAXPositionAttribute);
        CFTypeRef dimensions = sip_native_attribute(ref, kAXSizeAttribute);
        if (position && dimensions && CFGetTypeID(position) == AXValueGetTypeID() && CFGetTypeID(dimensions) == AXValueGetTypeID() &&
            AXValueGetValue(position, kAXValueTypeCGPoint, &point) && AXValueGetValue(dimensions, kAXValueTypeCGSize, &size)) {
            node->bounds = (struct sip_focus_rect){point.x, point.y, size.width, size.height};
            node->has_bounds = true;
        }
        if (position) CFRelease(position);
        if (dimensions) CFRelease(dimensions);
    }
    // Native locate verifies actual AXPress support on the selected button.
    node->press = node->role == SIP_MC_BUTTON;
    return (int)index;
}

static bool sip_native_subtree(struct sip_native_tree *tree, AXUIElementRef ref, int parent, const char *identifier, int depth)
{
    if (depth > 5) { tree->failure.reason = "depth limit"; return false; }
    int index = sip_native_node(tree, ref, parent, identifier);
    if (index < 0) return false;
    bool list = !strcmp(identifier, "mc.spaces.list");
    CFArrayRef children = NULL;
    AXError status;
    if (!sip_native_children(ref, &children, &status)) {
        tree->failure.reason = parent < 0 ? "root children" : "Mission Control children";
        tree->failure.status = status;
        return false;
    }
    bool success = true;
    CFIndex count = children ? CFArrayGetCount(children) : 0;
    if (!strcmp(identifier, "mc") && count) tree->visible = true;
    if (!strcmp(identifier, "mc.display")) tree->visible = true;
    for (CFIndex i = 0; i < count; ++i) {
        if (sip_native_now(NULL) >= tree->deadline) { tree->failure.reason = "scan timed out"; success = false; break; }
        AXUIElementRef child = (AXUIElementRef)CFArrayGetValueAtIndex(children, i);
        if (CFGetTypeID(child) != AXUIElementGetTypeID()) { tree->failure.reason = "invalid child"; success = false; break; }
        AXUIElementSetMessagingTimeout(child, 0.03f);
        if (list) {
            if (sip_native_node(tree, child, index, "") < 0) { success = false; break; }
            continue;
        }
        char id[64] = {0};
        CFTypeRef value = sip_native_attribute(child, CFSTR("AXIdentifier"));
        if (value) { sip_native_string(value, id, sizeof(id)); CFRelease(value); }
        bool wanted = (parent < 0 && (!strcmp(id, "mc") || !strcmp(id, "mc.display"))) ||
                      (!strcmp(identifier, "mc") && !strcmp(id, "mc.display")) ||
                      (!strcmp(identifier, "mc.display") && !strcmp(id, "mc.spaces")) ||
                      (!strcmp(identifier, "mc.spaces") && !strcmp(id, "mc.spaces.list"));
        if (wanted && !sip_native_subtree(tree, child, index, id, depth + 1)) { success = false; break; }
    }
    if (children) CFRelease(children);
    return success;
}

static struct sip_native_tree *sip_native_tree_copy(NSRunningApplication *application, struct sip_native_failure *failure)
{
    if (!application || [application isTerminated] || [application processIdentifier] <= 0) {
        if (failure) failure->reason = "provider unavailable";
        return NULL;
    }
    struct sip_native_tree *tree = calloc(1, sizeof(*tree));
    if (!tree) {
        if (failure) failure->reason = "allocation failed";
        return NULL;
    }
    tree->application = [application retain];
    tree->model.pid = (uint32_t)[application processIdentifier];
    tree->deadline = sip_native_now(NULL) + UINT64_C(250000000);
    AXUIElementRef app = AXUIElementCreateApplication((pid_t)tree->model.pid);
    bool success = app && sip_native_subtree(tree, app, -1, "", 0);
    if (app) CFRelease(app);
    if (!success) {
        if (failure) {
            *failure = tree->failure;
            if (!failure->reason) failure->reason = "cannot create application element";
        }
        sip_native_tree_free(tree);
        return NULL;
    }
    return tree;
}

static NSArray *sip_native_providers(void)
{
    NSMutableArray *result = [NSMutableArray array];
    [result addObjectsFromArray:[NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"]];
    [result addObjectsFromArray:[NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.WindowManager"]];
    return result;
}

static bool sip_native_capture_failed(struct sip_focus_world *world, const char *reason)
{
    snprintf(world->diagnostic, sizeof(world->diagnostic), "%s", reason);
    return false;
}

static bool sip_native_validate_world(struct sip_focus_world *world)
{
    if (sip_native_input() != world->input) {
        world->input_raced_capture = true;
        return sip_native_capture_failed(world, "Input changed during desktop capture.");
    }
    const char *issue = sip_focus_world_issue(world);
    return issue ? sip_native_capture_failed(world, issue) : true;
}

bool sip_desktop_capture_world(struct sip_focus_world *world)
{
    memset(world, 0, sizeof(*world));
    if (!AXIsProcessTrusted()) return sip_native_capture_failed(world, "Yabai is not trusted for Accessibility.");
    world->trusted = true;
    world->input = sip_native_input();
    CFStringRef active = display_manager_active_display_uuid();
    if (!active) return sip_native_capture_failed(world, "Missing menu-bar display identifier.");
    world->active_display = display_id(active);
    CFRelease(active);
    int count = 0;
    uint32_t *displays = display_manager_active_display_list(&count);
    if (!displays || count <= 0 || count > SIP_FOCUS_MAX_DISPLAYS) return sip_native_capture_failed(world, "Cannot list active displays.");
    world->display_count = (size_t)count;
    for (int i = 0; i < count; ++i) {
        struct sip_focus_display *display = &world->displays[i];
        display->id = displays[i];
        CFStringRef uuid = display_uuid(display->id);
        bool valid = sip_native_string(uuid, display->uuid, sizeof(display->uuid));
        if (uuid) CFRelease(uuid);
        if (!valid) return sip_native_capture_failed(world, "Cannot read display UUID.");
        CGRect bounds = CGDisplayBounds(display->id);
        display->bounds = (struct sip_focus_rect){bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height};
        display->visible = display_space_id(display->id);
        int spaces = 0;
        uint64_t *ids = display_space_list(display->id, &spaces);
        if (!ids || spaces <= 0 || world->space_count + (size_t)spaces > SIP_FOCUS_MAX_SPACES) {
            return sip_native_capture_failed(world, "Cannot read display Space list.");
        }
        for (int j = 0; j < spaces; ++j) {
            struct sip_focus_space *space = &world->spaces[world->space_count++];
            space->id = ids[j];
            space->display = display->id;
            space->user = space_is_user(space->id);
            CFStringRef name = SLSSpaceCopyName(g_connection, space->id);
            valid = sip_native_string(name, space->uuid, sizeof(space->uuid));
            if (name) CFRelease(name);
            if (!valid) {
                snprintf(world->diagnostic, sizeof(world->diagnostic), "Cannot read UUID for Space %llu.", (unsigned long long)space->id);
                return false;
            }
        }
    }
    NSArray *providers = sip_native_providers();
    if (![providers count] || [providers count] > SIP_FOCUS_MAX_PROVIDERS) {
        return sip_native_capture_failed(world, "Cannot enumerate Mission Control providers.");
    }
    for (NSRunningApplication *app in providers) world->providers[world->provider_count++] = (uint32_t)[app processIdentifier];
    return sip_native_validate_world(world);
}

static bool sip_native_capture(void *context, struct sip_focus_world *world)
{
    struct sip_native_context *native = context;
    if (!sip_desktop_capture_world(world)) return false;
    NSArray *providers = sip_native_providers();
    if ([providers count] != world->provider_count) return sip_native_capture_failed(world, "Mission Control provider list changed.");
    size_t index = 0;
    for (NSRunningApplication *app in providers) {
        if ((uint32_t)[app processIdentifier] != world->providers[index++]) {
            return sip_native_capture_failed(world, "Mission Control provider PID changed.");
        }
        struct sip_native_failure failure = {0};
        struct sip_native_tree *tree = sip_native_tree_copy(app, &failure);
        if (!tree) {
            const char *provider = [[app bundleIdentifier] isEqualToString:@"com.apple.dock"] ? "Dock" : "WindowManager";
            if (failure.status) {
                snprintf(world->diagnostic, sizeof(world->diagnostic), "%s AX %s (%d).", provider, failure.reason, (int)failure.status);
            } else {
                snprintf(world->diagnostic, sizeof(world->diagnostic), "%s AX %s.", provider, failure.reason);
            }
            return false;
        }
        world->mission_control |= tree->visible;
        sip_native_tree_free(tree);
    }
    // Cached legacy notifications are only a conservative pre-open guard.
    if (!native->requested && mission_control_is_active()) world->mission_control = true;
    if (!sip_native_validate_world(world)) return false;
    native->capture_input = world->input;
    return true;
}

static bool sip_native_open(void *context)
{
    struct sip_native_context *native = context;
    if (!AXIsProcessTrusted() || ![sip_native_providers() count] || sip_native_input() != native->capture_input) return false;
    native->requested = true;
    CoreDockSendNotification(CFSTR("com.apple.expose.awake"), 0);
    return true;
}

static enum sip_mc_probe sip_native_locate(void *context, const struct sip_focus_world *world, uint64_t sid, struct sip_focus_target *target)
{
    (void)context;
    struct sip_native_selection *selection = NULL;
    for (NSRunningApplication *app in sip_native_providers()) {
        struct sip_native_tree *tree = sip_native_tree_copy(app, NULL);
        if (!tree) { if (selection) { sip_native_tree_free(selection->tree); free(selection); } return SIP_MC_INVALID; }
        struct sip_mc_match match;
        enum sip_mc_probe found = sip_mc_map_target(&tree->model, world, sid, &match);
        if (found == SIP_MC_READY && !sip_native_action(tree->refs[match.button_node], kAXPressAction)) found = SIP_MC_INVALID;
        if (found == SIP_MC_INVALID || (found == SIP_MC_READY && selection)) {
            sip_native_tree_free(tree);
            if (selection) { sip_native_tree_free(selection->tree); free(selection); }
            return SIP_MC_INVALID;
        }
        if (found == SIP_MC_READY) {
            selection = calloc(1, sizeof(*selection));
            if (!selection) { sip_native_tree_free(tree); return SIP_MC_INVALID; }
            selection->tree = tree;
            selection->match = match;
        } else {
            sip_native_tree_free(tree);
        }
    }
    if (!selection) return SIP_MC_WAIT;
    target->opaque = selection;
    target->provider = selection->tree->model.pid;
    return SIP_MC_READY;
}

static bool sip_native_alive(void *context, const struct sip_focus_target *target)
{
    (void)context;
    struct sip_native_selection *selection = target->opaque;
    return selection && selection->tree->model.pid == target->provider && ![selection->tree->application isTerminated];
}

static bool sip_native_press(void *context, struct sip_focus_target *target)
{
    if (!sip_native_alive(context, target) || sip_native_input() != target->input) return false;
    struct sip_native_selection *selection = target->opaque;
    CFArrayRef children = NULL;
    if (!sip_native_children(selection->tree->refs[selection->match.list_node], &children, NULL) || !children) return false;
    bool same = (size_t)CFArrayGetCount(children) == selection->match.count &&
                CFEqual(CFArrayGetValueAtIndex(children, (CFIndex)selection->match.ordinal), selection->tree->refs[selection->match.button_node]);
    CFRelease(children);
    AXUIElementRef button = selection->tree->refs[selection->match.button_node];
    return same && sip_native_input() == target->input && sip_native_action(button, kAXPressAction) &&
           AXUIElementPerformAction(button, kAXPressAction) == kAXErrorSuccess;
}

static bool sip_native_cancel(void *context, const struct sip_focus_target *target)
{
    if (!sip_native_alive(context, target) || sip_native_input() != target->input) return false;
    struct sip_native_selection *selection = target->opaque;
    AXUIElementRef group = selection->tree->refs[selection->match.display_node];
    // Never blindly toggle the overlay or send Escape to an unknown focus owner.
    return sip_native_action(group, kAXCancelAction) && AXUIElementPerformAction(group, kAXCancelAction) == kAXErrorSuccess;
}

static void sip_native_release(void *context, struct sip_focus_target *target)
{
    struct sip_native_context *native = context;
    struct sip_native_selection *selection = target->opaque;
    if (selection) { sip_native_tree_free(selection->tree); free(selection); }
    target->opaque = NULL;
    native->requested = false;
}

static struct sip_focus_ops g_sip_focus_io = {
    .context = &g_sip_native_context, .now = sip_native_now, .capture = sip_native_capture,
    .open = sip_native_open, .locate = sip_native_locate, .press = sip_native_press,
    .alive = sip_native_alive, .cancel = sip_native_cancel, .release = sip_native_release,
};
static struct sip_focus_controller g_sip_focus_controller;
static bool g_sip_focus_tick_pending;
static _Thread_local char g_sip_focus_request_error[256];

bool sip_space_focus_preflight(char *message, size_t capacity)
{
    if (sip_fallbacks_busy()) {
        snprintf(message, capacity, "A SIP fallback operation is pending.");
        return false;
    }
    struct sip_focus_world world = {0};
    bool captured = g_sip_focus_io.capture(g_sip_focus_io.context, &world);
    const char *issue = sip_focus_capture_issue(&world, captured);
    if (issue) {
        snprintf(message, capacity, "%s", issue);
        return false;
    }
    snprintf(message, capacity, "Preflight OK: %zu displays, %zu Spaces, %zu AX providers; Mission Control %s.",
             world.display_count, world.space_count, world.provider_count, world.mission_control ? "open" : "closed");
    return true;
}

static void sip_native_schedule(uint64_t generation)
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.075 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        event_loop_post(&g_event_loop, SIP_FOCUS_TICK, (void *)(uintptr_t)generation, 0);
    });
}
static void (*g_sip_focus_schedule)(uint64_t) = sip_native_schedule;

static void sip_space_focus_schedule_next(void)
{
    if (g_sip_focus_controller.active && !g_sip_focus_tick_pending) {
        g_sip_focus_tick_pending = true;
        g_sip_focus_schedule(g_sip_focus_controller.generation);
    }
}

struct sip_focus_bridge { sip_focus_completion done; void *context; };
static void sip_space_focus_finished(void *context, bool success, const char *message)
{
    struct sip_focus_bridge *bridge = context;
    char copy[256];
    snprintf(copy, sizeof(copy), "%s", message);
    g_sip_focus_tick_pending = false;
    sip_fallbacks_end_operation();
    sip_focus_completion done = bridge->done;
    void *owner = bridge->context;
    free(bridge);
    if (done) done(owner, success, copy);
    else if (!success) warn("yabai: sip-fallbacks workspace switch: %s\n", copy);
}

enum sip_focus_result sip_space_focus_request_for_display(uint64_t sid, uint32_t display, sip_focus_completion done, void *context)
{
    *g_sip_focus_request_error = '\0';
    if (!sip_fallbacks_enabled() || g_sip_focus_controller.active || sip_fallbacks_busy()) {
        snprintf(g_sip_focus_request_error, sizeof(g_sip_focus_request_error), "SIP workspace switching is disabled or another operation is pending.");
        return SIP_FOCUS_FAILED;
    }
    struct sip_focus_bridge *bridge = calloc(1, sizeof(*bridge));
    if (!bridge) {
        snprintf(g_sip_focus_request_error, sizeof(g_sip_focus_request_error), "Unable to allocate workspace completion state.");
        return SIP_FOCUS_FAILED;
    }
    bridge->done = done;
    bridge->context = context;
    sip_fallbacks_begin_operation();
    enum sip_focus_result result = sip_focus_begin_on_display(&g_sip_focus_controller, &g_sip_focus_io, sid, display, sip_space_focus_finished, bridge);
    if (result == SIP_FOCUS_PENDING) {
        sip_space_focus_schedule_next();
    } else {
        snprintf(g_sip_focus_request_error, sizeof(g_sip_focus_request_error), "%s", g_sip_focus_controller.error);
        sip_fallbacks_end_operation();
        free(bridge);
    }
    return result;
}

enum sip_focus_result sip_space_focus_request(uint64_t sid, sip_focus_completion done, void *context)
{
    return sip_space_focus_request_for_display(sid, 0, done, context);
}

const char *sip_space_focus_error(void)
{
    return *g_sip_focus_request_error ? g_sip_focus_request_error : "The SIP-compatible workspace switch could not be completed.";
}

void sip_space_focus_tick(uint64_t generation, bool timer)
{
    if (!g_sip_focus_controller.active || generation != g_sip_focus_controller.generation) return;
    if (timer) g_sip_focus_tick_pending = false;
    sip_focus_observe(&g_sip_focus_controller, generation);
    sip_space_focus_schedule_next();
}

void sip_space_focus_notify(void)
{
    sip_space_focus_tick(g_sip_focus_controller.generation, false);
}
