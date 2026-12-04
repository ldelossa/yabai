// Included after window_manager.c: reuse its narrow, injectable per-window adapters.
struct sip_scratch_native_member {
    uint32_t wid;
    pid_t pid;
    ProcessSerialNumber psn;
    uintptr_t address;
    AXUIElementRef identity, bounded;
};
struct sip_scratch_native_context {
    char *label;
    size_t count;
    struct sip_scratch_native_member members[SCRATCHPAD_VISIBILITY_MAX_WINDOWS];
    struct sip_focus_world initial;
    bool captured;
    uint64_t target, deadline;
    uint32_t primary;
};
static struct sip_scratch_controller g_sip_scratch_controller;
static bool (*g_sip_scratch_world)(struct sip_focus_world *) = sip_desktop_capture_world;
static void (*g_sip_scratch_clamp)(struct scratchpad *, uint32_t) = scratchpad_clamp_frame_to_display;
static bool g_sip_scratch_tick_pending;
static _Thread_local char g_sip_scratch_request_error[384];
static _Thread_local char g_sip_scratch_member_error[160];

static struct window *sip_scratch_native_window(struct sip_scratch_native_context *context, size_t index)
{
    struct sip_scratch_native_member *saved = &context->members[index];
    struct window *window = window_manager_find_window(&g_window_manager, saved->wid);
    struct scratchpad *stack = window_manager_find_scratchpad_by_label(&g_window_manager, context->label);
    if (!stack) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "scratch stack disappeared"); return NULL; }
    if (!window) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u disappeared", saved->wid); return NULL; }
    if ((uintptr_t)window != saved->address) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u address changed", saved->wid); return NULL; }
    if (!window->application) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u application missing", saved->wid); return NULL; }
    if (window->application->pid != saved->pid) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u pid changed", saved->wid); return NULL; }
    if (window->application->is_hidden) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u application hidden", saved->wid); return NULL; }
    if (memcmp(&window->application->psn, &saved->psn, sizeof(saved->psn))) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u PSN changed", saved->wid); return NULL; }
    if (!window->ref) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u AX ref missing", saved->wid); return NULL; }
    if (!CFEqual(window->ref, saved->identity)) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u AX identity changed", saved->wid); return NULL; }
    if (scratchpad_index_of_member(stack, window) < 0) { snprintf(g_sip_scratch_member_error, sizeof(g_sip_scratch_member_error), "member window %u no longer in stack", saved->wid); return NULL; }
    return window;
}

static AXUIElementRef sip_scratch_bounded_ref(struct window *window)
{
    AXUIElementRef application = AXUIElementCreateApplication(window->application->pid);
    if (!application) return NULL;
    if (AXUIElementSetMessagingTimeout(application, 1.0f) != kAXErrorSuccess) { CFRelease(application); return NULL; }
    CFArrayRef windows = NULL;
    AXError error = AXUIElementCopyAttributeValue(application, kAXWindowsAttribute, (CFTypeRef *)&windows);
    CFRelease(application);
    AXUIElementRef result = NULL;
    if (error == kAXErrorSuccess && windows && CFGetTypeID(windows) == CFArrayGetTypeID() && CFArrayGetCount(windows) <= 256) {
        for (CFIndex i = 0; i < CFArrayGetCount(windows); ++i) {
            AXUIElementRef ref = (AXUIElementRef)CFArrayGetValueAtIndex(windows, i);
            if (CFGetTypeID(ref) == AXUIElementGetTypeID() && CFEqual(ref, window->ref)) {
                result = (AXUIElementRef)CFRetain(ref);
                if (AXUIElementSetMessagingTimeout(result, 1.0f) != kAXErrorSuccess) { CFRelease(result); result = NULL; }
                break;
            }
        }
    }
    if (windows) CFRelease(windows);
    return result;
}

static bool sip_scratch_native_capture(void *opaque, struct sip_focus_world *world, struct sip_scratch_member_state *members, size_t count)
{
    struct sip_scratch_native_context *context = opaque;
    if (count != context->count || !g_sip_scratch_world(world)) return false;
    // Do not open, close or probe controls in Mission Control for a scratch action.
    // This legacy-state guard is conservative; actual27.2.1 MC state still needs live validation.
    world->mission_control = mission_control_is_active();
    if (!context->captured) {
        context->initial = *world;
        context->target = sip_scratch_current(world);
        context->captured = true;
        uint64_t now = sip_async_now_ns();
        if (now > UINT64_MAX - SIP_SCRATCH_TIMEOUT_NS) return false;
        context->deadline = now + SIP_SCRATCH_TIMEOUT_NS;
    }
    uint64_t deadline = sip_async_now_ns() + UINT64_C(250000000);
    for (size_t i = 0; i < count; ++i) {
        members[i] = (struct sip_scratch_member_state){ .wid = context->members[i].wid };
        struct window *window = sip_scratch_native_window(context, i);
        if (!window) {
            snprintf(world->diagnostic, sizeof(world->diagnostic), "%s", g_sip_scratch_member_error);
            return false;
        }
        if (sip_async_now_ns() >= deadline) { snprintf(world->diagnostic, sizeof(world->diagnostic), "scratch member capture timed out"); return false; }
        struct window proxy = *window;
        proxy.ref = context->members[i].bounded;
        members[i].identity = context->members[i].address;
        members[i].valid = g_scratchpad_io.ax_read(&proxy, &members[i].hidden);
        if (!members[i].valid) snprintf(world->diagnostic, sizeof(world->diagnostic), "AX read failed for member window %u", context->members[i].wid);
        members[i].writable = g_scratchpad_io.ax_can_write(&proxy);
        members[i].space = g_scratchpad_io.window_space(window->id);
        members[i].sticky = g_scratchpad_io.sticky(window->id);
    }
    return true;
}

static uint64_t sip_scratch_native_now(void *context) { (void)context; return sip_async_now_ns(); }

static bool sip_scratch_native_write(void *opaque, size_t index, bool hidden)
{
    struct sip_scratch_native_context *context = opaque;
    struct window *window = sip_scratch_native_window(context, index);
    if (!window) return false;
    if (!hidden) {
        struct sip_focus_world world;
        if (!g_sip_scratch_world(&world) || sip_scratch_current(&world) != context->target || world.input != context->initial.input ||
            !sip_focus_topology_equal(&context->initial, &world) ||
            (g_scratchpad_io.window_space(window->id) != context->target && !g_scratchpad_io.sticky(window->id))) return false;
        // Re-check the entire captured stack immediately before each restore.
        // Refuse unsafe rollback unminimization on an old/background desktop too.
        for (size_t i = 0; i < context->count; ++i) {
            struct window *member = sip_scratch_native_window(context, i);
            if (!member || (g_scratchpad_io.window_space(member->id) != context->target && !g_scratchpad_io.sticky(member->id))) return false;
        }
    }
    struct window proxy = *window;
    proxy.ref = context->members[index].bounded;
    return g_scratchpad_io.ax_write(&proxy, hidden);
}

static bool sip_scratch_native_move(void *opaque, uint64_t target, const uint32_t *ids, size_t count)
{
    struct sip_scratch_native_context *context = opaque;
    struct sip_focus_world world;
    if (!count || !SLSPerformAsynchronousBridgedWindowManagementOperation || !g_sip_scratch_world(&world) ||
        !sip_focus_topology_equal(&context->initial, &world) || world.input != context->initial.input ||
        sip_scratch_current(&world) != target) return false;
    Class cls = objc_getClass("SLSBridgedMoveWindowsToManagedSpaceOperation");
    SEL selector = sel_registerName("initWithWindows:spaceID:");
    if (!cls || ![cls instancesRespondToSelector:selector]) return false;
    CFArrayRef numbers = cfarray_of_cfnumbers((void *)ids, sizeof(uint32_t), (int)count, kCFNumberSInt32Type);
    if (!numbers) return false;
    id operation = nil;
    @try {
        operation = ((id (*)(id, SEL, id, uint64_t))objc_msgSend)([cls alloc], selector, (__bridge id)numbers, target);
        if (operation) SLSPerformAsynchronousBridgedWindowManagementOperation(operation);
    } @catch (NSException *exception) {
        (void)exception;
        [operation release];
        CFRelease(numbers);
        return false;
    }
    CFRelease(numbers);
    if (!operation) return false;
    [operation release];
    // Queued is not moved. Only subsequent fresh member mappings authorize reveal.
    return true;
}

static bool sip_scratch_native_ready(struct sip_scratch_native_context *context, struct sip_focus_world *world)
{
    struct sip_scratch_member_state members[SCRATCHPAD_VISIBILITY_MAX_WINDOWS] = {0};
    if (!sip_scratch_native_capture(context, world, members, context->count) || !world->trusted || world->mission_control ||
        !sip_focus_topology_equal(&context->initial, world) || world->input != context->initial.input ||
        world->active_display != context->initial.active_display || sip_scratch_current(world) != context->target) return false;
    for (size_t i = 0; i < context->count; ++i) {
        if (!members[i].valid || members[i].hidden || (!members[i].sticky && members[i].space != context->target)) return false;
    }
    struct scratchpad *stack = window_manager_find_scratchpad_by_label(&g_window_manager, context->label);
    return stack && (size_t)buf_len(stack->members) == context->count;
}

static bool sip_scratch_native_commit(void *opaque, bool hidden, const struct sip_focus_world *observed)
{
    struct sip_scratch_native_context *context = opaque;
    struct scratchpad *stack = window_manager_find_scratchpad_by_label(&g_window_manager, context->label);
    if (!stack || (size_t)buf_len(stack->members) != context->count) return false;
    if (hidden) {
        stack->visible = false;
        if (string_equals(g_window_manager.scratchpad_active_label, context->label)) scratchpad_clear_active(&g_window_manager);
        g_scratchpad_io.selector_destroy(stack);
        // Let the OS choose background focus; never activate an old-space window/Finder.
        return true;
    }
    struct sip_focus_world world;
    if (!sip_scratch_native_ready(context, &world)) return false;
    struct scratchpad geometry = *stack;
    g_sip_scratch_clamp(&geometry, observed->active_display);
    struct area area = geometry.node.area;
    for (size_t i = 0; i < context->count; ++i) {
        struct window *window = sip_scratch_native_window(context, i);
        if (!window || sip_async_now_ns() >= context->deadline || !g_sip_scratch_world(&world) || world.input != context->initial.input ||
            !sip_focus_topology_equal(&context->initial, &world) || sip_scratch_current(&world) != context->target ||
            (g_scratchpad_io.window_space(window->id) != context->target && !g_scratchpad_io.sticky(window->id))) return false;
        struct window proxy = *window;
        proxy.ref = context->members[i].bounded;
        g_scratchpad_io.frame(&proxy, area.x, area.y, area.w, area.h);
    }
    if (sip_async_now_ns() >= context->deadline || !sip_scratch_native_ready(context, &world)) return false;
    struct window *primary = window_manager_find_window(&g_window_manager, context->primary);
    if (!primary || scratchpad_index_of_member(stack, primary) < 0) return false;
    size_t index = 0;
    while (index < context->count && context->members[index].wid != context->primary) ++index;
    if (index == context->count || !sip_scratch_native_window(context, index)) return false;
    struct window proxy = *primary;
    proxy.ref = context->members[index].bounded;
    g_scratchpad_io.focus(&proxy);
    // Focus is a request, not evidence. Verify the desktop did not follow an old Space.
    if (!sip_scratch_native_ready(context, &world)) return false;
    stack->node.area = area;
    for (size_t i = 0; i < context->count; ++i) {
        struct scratchpad_member *member = &stack->members[i];
        member->expected_frame = CGRectMake(area.x, area.y, area.w, area.h);
        member->frame_sync_pending = true;
        member->frame_sync_observed_origin = member->frame_sync_observed_size = false;
    }
    scratchpad_update_order(stack, primary);
    scratchpad_set_active(&g_window_manager, stack->label);
    stack->visible = true;
    g_scratchpad_io.selector_update(stack, primary->id);
    return true;
}

static void sip_scratch_native_release(void *opaque, bool success)
{
    struct sip_scratch_native_context *context = opaque;
    struct scratchpad *stack = window_manager_find_scratchpad_by_label(&g_window_manager, context->label);
    if (stack) {
        stack->operation_pending = false;
        stack->operation_failed = !success;
        stack->transition = SCRATCHPAD_TRANSITION_IDLE;
    }
    struct sip_focus_world world;
    uint64_t active = context->captured && g_sip_scratch_world(&world) && world.trusted ? sip_scratch_current(&world) : 0;
    bool visible = active != 0;
    for (size_t i = 0; i < context->count; ++i) {
        struct window *window = sip_scratch_native_window(context, i);
        if (window && context->members[i].bounded) {
            struct window proxy = *window;
            proxy.ref = context->members[i].bounded;
            bool minimized;
            if (g_scratchpad_io.ax_read(&proxy, &minimized)) {
                if (minimized) window_set_flag(window, WINDOW_MINIMIZE);
                else window_clear_flag(window, WINDOW_MINIMIZE);
                visible &= !minimized && (g_scratchpad_io.window_space(window->id) == active || g_scratchpad_io.sticky(window->id));
            } else visible = false;
        } else visible = false;
        if (context->members[i].identity) CFRelease(context->members[i].identity);
        if (context->members[i].bounded) CFRelease(context->members[i].bounded);
    }
    if (stack && !success) stack->visible = visible;
    free(context->label);
    free(context);
}

static bool sip_scratch_native_prepare(const char *label, struct sip_scratch_ops *ops, size_t *count, char *error, size_t capacity)
{
    struct scratchpad *stack = window_manager_find_scratchpad_by_label(&g_window_manager, (char *)label);
    if (!stack) { snprintf(error, capacity, "Unknown scratch stack '%s'.", label); return false; }
    if (stack->operation_pending || !stack->node.window_count || buf_len(stack->members) > SCRATCHPAD_VISIBILITY_MAX_WINDOWS || !scratchpad_prepare_backend(stack)) {
        snprintf(error, capacity, "Scratch stack is busy, too large, empty or pinned to another backend."); return false;
    }
    struct sip_scratch_native_context *context = calloc(1, sizeof(*context));
    if (!context) { snprintf(error, capacity, "Unable to allocate scratch ownership."); return false; }
    context->label = strdup(label);
    if (!context->label) { free(context); snprintf(error, capacity, "Unable to copy scratch label."); return false; }
    context->count = (size_t)buf_len(stack->members);
    context->primary = stack->node.window_order[0];
    stack->operation_pending = true;
    scratchpad_clear_capture(&g_window_manager);
    bool valid = context->label != NULL;
    uint64_t deadline = sip_async_now_ns() + UINT64_C(250000000);
    for (size_t i = 0; valid && i < context->count; ++i) {
        struct window *window = stack->members[i].window;
        valid = window && window->ref && window->application && window->application->pid > 0 &&
                CFGetTypeID(window->ref) == AXUIElementGetTypeID() && sip_async_now_ns() < deadline;
        if (!valid) break;
        struct sip_scratch_native_member *saved = &context->members[i];
        saved->wid = window->id;
        saved->pid = window->application->pid;
        saved->psn = window->application->psn;
        saved->address = (uintptr_t)window;
        saved->identity = (AXUIElementRef)CFRetain(window->ref);
        saved->bounded = sip_scratch_bounded_ref(window);
        valid = saved->bounded != NULL;
    }
    if (!valid) {
        snprintf(error, capacity, "Cannot retain bounded Accessibility identities for every scratch member.");
        sip_scratch_native_release(context, false);
        return false;
    }
    *count = context->count;
    *ops = (struct sip_scratch_ops){ .context = context, .reapply = true, .now = sip_scratch_native_now, .capture = sip_scratch_native_capture,
        .move = sip_scratch_native_move, .write = sip_scratch_native_write, .commit = sip_scratch_native_commit, .release = sip_scratch_native_release };
    return true;
}
static bool (*g_sip_scratch_prepare)(const char *, struct sip_scratch_ops *, size_t *, char *, size_t) = sip_scratch_native_prepare;

static void sip_scratch_native_schedule(uint64_t generation)
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.075 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        event_loop_post(&g_event_loop, SIP_SCRATCH_TICK, (void *)(uintptr_t)generation, 0);
    });
}
static void (*g_sip_scratch_schedule)(uint64_t) = sip_scratch_native_schedule;
static void sip_scratch_schedule_next(void)
{
    if (g_sip_scratch_controller.active && !g_sip_scratch_tick_pending) {
        g_sip_scratch_tick_pending = true;
        g_sip_scratch_schedule(g_sip_scratch_controller.generation);
    }
}
static void sip_scratch_finished(void *opaque, bool success, const char *message)
{
    struct sip_focus_bridge *bridge = opaque;
    char copy[384];
    snprintf(copy, sizeof(copy), "%s", message);
    g_sip_scratch_tick_pending = false;
    sip_fallbacks_end_operation();
    sip_focus_completion done = bridge->done;
    void *context = bridge->context;
    free(bridge);
    if (done) done(context, success, copy);
    else if (!success) warn("yabai: sip-fallbacks scratch: %s\n", copy);
}
enum sip_scratch_result sip_scratch_request(const char *label, enum sip_scratch_action action, sip_focus_completion done, void *context)
{
    *g_sip_scratch_request_error = '\0';
    if (!sip_fallbacks_enabled() || sip_fallbacks_busy() || !label || !*label) {
        snprintf(g_sip_scratch_request_error, sizeof(g_sip_scratch_request_error), "SIP scratch handling is disabled, busy or missing a label.");
        return SIP_SCRATCH_FAILED;
    }
    struct sip_focus_bridge *bridge = calloc(1, sizeof(*bridge));
    if (!bridge) return SIP_SCRATCH_FAILED;
    bridge->done = done;
    bridge->context = context;
    sip_fallbacks_begin_operation();
    struct sip_scratch_ops ops = {0};
    size_t count = 0;
    if (!g_sip_scratch_prepare(label, &ops, &count, g_sip_scratch_request_error, sizeof(g_sip_scratch_request_error))) {
        sip_fallbacks_end_operation(); free(bridge); return SIP_SCRATCH_FAILED;
    }
    enum sip_scratch_result result = sip_scratch_begin(&g_sip_scratch_controller, &ops, count, action, sip_scratch_finished, bridge);
    if (result == SIP_SCRATCH_PENDING) sip_scratch_schedule_next();
    else {
        snprintf(g_sip_scratch_request_error, sizeof(g_sip_scratch_request_error), "%s", g_sip_scratch_controller.error);
        ops.release(ops.context, false);
        sip_fallbacks_end_operation();
        free(bridge);
    }
    return result;
}
const char *sip_scratch_error(void) { return *g_sip_scratch_request_error ? g_sip_scratch_request_error : "Scratch operation failed."; }
bool sip_scratch_busy(void) { return g_sip_scratch_controller.active; }
void sip_scratch_tick(uint64_t generation, bool timer)
{
    if (!g_sip_scratch_controller.active || generation != g_sip_scratch_controller.generation) return;
    if (timer) g_sip_scratch_tick_pending = false;
    sip_scratch_observe(&g_sip_scratch_controller, generation);
    sip_scratch_schedule_next();
}
void sip_scratch_notify(void) { sip_scratch_tick(g_sip_scratch_controller.generation, false); }
