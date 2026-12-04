extern struct event_loop g_event_loop;
extern struct space_manager g_space_manager;
extern struct display_manager g_display_manager;

struct space_workflow_pending_create
{
    bool active;
    uint32_t did;
    uint64_t generation;
    char *label;
};

static struct space_workflow_pending_create g_space_workflow_pending_create;
static uint64_t g_space_workflow_generation;
static _Atomic uint64_t g_space_workflow_focus_generation;

uint64_t space_workflow_focus_result_generation(void)
{
    return atomic_load_explicit(&g_space_workflow_focus_generation, memory_order_acquire);
}

void space_workflow_invalidate_focus_result(void)
{
    atomic_fetch_add_explicit(&g_space_workflow_focus_generation, 1, memory_order_acq_rel);
}

static bool space_workflow_reserve_create(uint32_t did, const char *label)
{
    if (g_space_workflow_pending_create.active) return false;
    g_space_workflow_pending_create = (struct space_workflow_pending_create) {
        .active = true,
        .did = did,
        .generation = ++g_space_workflow_generation,
        .label = label && *label ? strdup(label) : NULL,
    };
    sip_fallbacks_begin_operation();
    return true;
}

static void space_workflow_clear_pending_create(void)
{
    if (g_space_workflow_pending_create.active) sip_fallbacks_end_operation();
    free(g_space_workflow_pending_create.label);
    memset(&g_space_workflow_pending_create, 0, sizeof(g_space_workflow_pending_create));
}

static bool space_workflow_expire_create(uint64_t generation)
{
    if (!g_space_workflow_pending_create.active || generation != g_space_workflow_pending_create.generation) return false;
    space_workflow_clear_pending_create();
    return true;
}

static bool space_workflow_take_created_label(uint32_t did, char **label)
{
    if (!g_space_workflow_pending_create.active || did != g_space_workflow_pending_create.did) return false;
    *label = g_space_workflow_pending_create.label;
    g_space_workflow_pending_create.label = NULL;
    space_workflow_clear_pending_create();
    return true;
}

static char *space_workflow_copy_string(char *string)
{
    return string && *string ? strdup(string) : NULL;
}

void space_workflow_destroy_snapshot(struct space_workflow_snapshot *snapshot)
{
    if (!snapshot) return;

    for (int i = 0; i < snapshot->count; ++i) {
        free(snapshot->spaces[i].label);
    }
    free(snapshot->spaces);
    free(snapshot->displays);
    free(snapshot->focused_label);
    free(snapshot);
}

static struct space_workflow_snapshot *space_workflow_create_snapshot(enum command_palette_native_action action, bool nested)
{
    struct space_workflow_snapshot *snapshot = calloc(1, sizeof(struct space_workflow_snapshot));
    snapshot->action = action;
    snapshot->nested = nested;
    snapshot->focused_sid = space_manager_active_space();

    struct space_label *focused_label = space_manager_get_label_for_space(&g_space_manager, snapshot->focused_sid);
    snapshot->focused_label = focused_label ? strdup(focused_label->label) : NULL;

    int display_count = 0;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    snapshot->display_count = display_count;
    snapshot->displays = calloc(display_count, sizeof(uint32_t));
    for (int display = 0; display < display_count; ++display) {
        uint32_t did = display_list[display];
        snapshot->displays[display] = did;
        int space_count = 0;
        uint64_t *space_list = display_space_list(did, &space_count);
        for (int i = 0; i < space_count; ++i) {
            uint64_t sid = space_list[i];
            if (!space_is_user(sid) && !space_is_fullscreen(sid)) continue;

            snapshot->spaces = realloc(snapshot->spaces, sizeof(struct space_workflow_space) * (snapshot->count + 1));
            struct space_workflow_space *space = &snapshot->spaces[snapshot->count++];
            memset(space, 0, sizeof(*space));
            space->sid = sid;
            space->index = space_manager_mission_control_index(sid);
            space->display_index = display_manager_display_id_arrangement(did);
            space->display_id = did;
            space->focused = sid == snapshot->focused_sid;
            space->display_current = sid == display_space_id(did);
            space->user_space = space_is_user(sid);

            struct view *view = space_manager_find_view(&g_space_manager, sid);
            space->layout = view ? view->layout : VIEW_FLOAT;

            int window_count = 0;
            space_window_list(sid, &window_count, false);
            space->window_count = window_count;

            struct space_label *label = space_manager_get_label_for_space(&g_space_manager, sid);
            space->label = label ? strdup(label->label) : NULL;
        }
    }

    return snapshot;
}

struct space_workflow_snapshot *space_workflow_create_space_snapshot(void)
{
    return space_workflow_create_snapshot(COMMAND_PALETTE_NATIVE_NONE, false);
}

static void space_workflow_deliver_snapshot(struct space_workflow_snapshot *snapshot)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        command_palette_show_space_workflow(snapshot);
    });
}

static void space_workflow_deliver_result(const char *message, bool success, bool close_panel)
{
    char *copy = message ? strdup(message) : strdup("");
    dispatch_async(dispatch_get_main_queue(), ^{
        command_palette_show_space_result(copy, success, close_panel);
        free(copy);
    });
}

static void space_workflow_deliver_sip_result(const char *message, bool success, uint64_t generation)
{
    char *copy = strdup(message ? message : "");
    dispatch_async(dispatch_get_main_queue(), ^{
        if (atomic_load_explicit(&g_space_workflow_focus_generation, memory_order_acquire) == generation) {
            command_palette_show_space_result(copy, success, success);
        }
        free(copy);
    });
}
static void (*g_sip_focus_deliver)(const char *, bool, uint64_t) = space_workflow_deliver_sip_result;

static void space_workflow_sip_completed(void *context, bool success, const char *message)
{
    uint64_t generation = *(uint64_t *)context;
    free(context);
    if (atomic_load_explicit(&g_space_workflow_focus_generation, memory_order_acquire) == generation) {
        g_sip_focus_deliver(message, success, generation);
    }
}

static void space_workflow_sip_focus(uint64_t sid, uint64_t generation)
{
    uint64_t *owner = malloc(sizeof(*owner));
    if (!owner) { g_sip_focus_deliver("Unable to allocate workspace completion state.", false, generation); return; }
    *owner = generation;
    enum sip_focus_result result = sip_space_focus_request(sid, space_workflow_sip_completed, owner);
    if (result != SIP_FOCUS_PENDING) {
        free(owner);
        g_sip_focus_deliver(result == SIP_FOCUS_COMPLETE ? "" : sip_space_focus_error(), result == SIP_FOCUS_COMPLETE, generation);
    }
}

static const char *space_workflow_error_message(enum space_op_error error)
{
    switch (error) {
    case SPACE_OP_ERROR_SUCCESS:              return "";
    case SPACE_OP_ERROR_SAME_SPACE:           return "The selected space is already focused.";
    case SPACE_OP_ERROR_DISPLAY_IS_ANIMATING: return "The display is currently animating.";
    case SPACE_OP_ERROR_IN_MISSION_CONTROL:   return "This action is unavailable while Mission Control is active.";
    case SPACE_OP_ERROR_SCRIPTING_ADDITION:   return scripting_addition_error_message();
    case SPACE_OP_ERROR_SIP_FALLBACK:         return sip_space_focus_error();
    case SPACE_OP_ERROR_PENDING:              return "Workspace switching is still pending.";
    case SPACE_OP_ERROR_INVALID_TYPE:         return "The selected space type does not support this action.";
    default:                                  return "The space action could not be completed.";
    }
}

void space_workflow_present(enum command_palette_native_action action, bool nested)
{
    struct space_workflow_request *request = calloc(1, sizeof(struct space_workflow_request));
    request->type = SPACE_WORKFLOW_PRESENT;
    request->action = action;
    request->nested = nested;
    event_loop_post(&g_event_loop, SPACE_WORKFLOW_REQUEST, request, 0);
}

void space_workflow_submit(enum command_palette_native_action action, uint64_t sid, char *text)
{
    struct space_workflow_request *request = calloc(1, sizeof(struct space_workflow_request));
    request->action = action;
    request->sid = sid;
    request->text = space_workflow_copy_string(text);

    switch (action) {
    case COMMAND_PALETTE_NATIVE_SPACE_CHOOSE:
        request->type = sid ? SPACE_WORKFLOW_FOCUS : SPACE_WORKFLOW_CREATE_AND_FOCUS;
        break;
    case COMMAND_PALETTE_NATIVE_SPACE_RELABEL:
        request->type = SPACE_WORKFLOW_RELABEL;
        break;
    case COMMAND_PALETTE_NATIVE_SPACE_LAYOUT_CYCLE:
        request->type = SPACE_WORKFLOW_LAYOUT_CYCLE;
        break;
    default:
        free(request->text);
        free(request);
        return;
    }

    event_loop_post(&g_event_loop, SPACE_WORKFLOW_REQUEST, request, 0);
}

void space_workflow_submit_layout(enum view_type layout)
{
    if (layout != VIEW_BSP && layout != VIEW_STACK && layout != VIEW_FLOAT) return;

    struct space_workflow_request *request = calloc(1, sizeof(struct space_workflow_request));
    request->type = SPACE_WORKFLOW_SET_LAYOUT;
    request->text = strdup(view_type_str[layout]);
    event_loop_post(&g_event_loop, SPACE_WORKFLOW_REQUEST, request, 0);
}

static void space_workflow_begin_create(struct space_workflow_request *request)
{
    uint64_t active_sid = space_manager_active_space();
    if (!space_workflow_reserve_create(space_display_id(active_sid), request->text)) {
        space_workflow_deliver_result("A space creation request is already in progress.", false, false);
        return;
    }

    enum space_op_error result = space_manager_add_space(active_sid);
    if (result != SPACE_OP_ERROR_SUCCESS) {
        space_workflow_clear_pending_create();
        space_workflow_deliver_result(space_workflow_error_message(result), false, false);
        return;
    }

    struct space_workflow_request *timeout = calloc(1, sizeof(struct space_workflow_request));
    timeout->type = SPACE_WORKFLOW_CREATE_TIMEOUT;
    timeout->generation = g_space_workflow_pending_create.generation;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_SEC), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        event_loop_post(&g_event_loop, SPACE_WORKFLOW_REQUEST, timeout, 0);
    });
}

static void space_workflow_relabel(struct space_workflow_request *request)
{
    uint64_t sid = request->sid ? request->sid : space_manager_active_space();
    struct space_label *existing = space_manager_get_label_for_space(&g_space_manager, sid);
    if (existing) space_manager_remove_label_for_space(&g_space_manager, sid);
    // The manager takes ownership of the label, so hand it a copy. The
    // request cleanup below frees request->text after the relabel completes.
    if (request->text && *request->text) space_manager_set_label_for_space(&g_space_manager, sid, space_workflow_copy_string(request->text));
    space_workflow_deliver_result("", true, true);
}

enum view_type space_workflow_next_layout(enum view_type layout)
{
    return layout == VIEW_STACK ? VIEW_BSP
         : layout == VIEW_BSP ? VIEW_FLOAT
         : VIEW_STACK;
}

static void space_workflow_cycle_layout(void)
{
    uint64_t sid = space_manager_active_space();
    if (!space_is_user(sid)) {
        space_workflow_deliver_result("Cannot change the layout of a macOS fullscreen space.", false, false);
        return;
    }

    struct view *view = space_manager_find_view(&g_space_manager, sid);
    enum view_type layout = space_workflow_next_layout(view->layout);
    view_set_flag(view, VIEW_LAYOUT);
    space_manager_set_layout_for_space(&g_space_manager, sid, layout);
    space_workflow_deliver_result("", true, true);
}

void space_workflow_present_picker(const char *action_identifier, enum command_palette_picker_kind kind, uint32_t focused_wid)
{
    struct space_workflow_request *request = calloc(1, sizeof(struct space_workflow_request));
    request->type = SPACE_WORKFLOW_PRESENT_PICKER;
    request->picker_kind = kind;
    request->wid = focused_wid;
    request->text = strdup(action_identifier && *action_identifier ? action_identifier : "");
    event_loop_post(&g_event_loop, SPACE_WORKFLOW_REQUEST, request, 0);
}

static struct space_workflow_picker_snapshot *space_workflow_create_picker_snapshot(enum command_palette_picker_kind kind, const char *action_identifier, uint32_t focused_wid)
{
    struct space_workflow_snapshot *space_snapshot = space_workflow_create_space_snapshot();
    if (!space_snapshot) return NULL;

    struct space_workflow_picker_snapshot *snapshot = calloc(1, sizeof(struct space_workflow_picker_snapshot));
    snapshot->kind = kind;
    snapshot->action_identifier = strdup(action_identifier && *action_identifier ? action_identifier : "");
    snapshot->spaces = space_snapshot->spaces;
    snapshot->space_count = space_snapshot->count;
    snapshot->focused_sid = space_snapshot->focused_sid;

    snapshot->display_count = space_snapshot->display_count;
    snapshot->displays = calloc(snapshot->display_count, sizeof(struct space_workflow_display_item));
    for (int i = 0; i < snapshot->display_count; ++i) {
        uint32_t did = space_snapshot->displays[i];
        snapshot->displays[i].did = did;
        snapshot->displays[i].index = display_manager_display_id_arrangement(did);
        CGRect frame = CGDisplayBounds(did);
        snapshot->displays[i].x = (int)frame.origin.x;
        snapshot->displays[i].y = (int)frame.origin.y;
        snapshot->displays[i].w = (int)frame.size.width;
        snapshot->displays[i].h = (int)frame.size.height;
    }
    free(space_snapshot->displays);
    free(space_snapshot->focused_label);
    free(space_snapshot);

    struct window *focused_window = window_manager_focused_window(&g_window_manager);
    snapshot->focused_wid = focused_wid ? focused_wid : focused_window ? focused_window->id : 0;

    if (kind == COMMAND_PALETTE_PICKER_SCRATCHPAD) {
        snapshot->scratchpad_count = buf_len(g_window_manager.scratchpads);
        snapshot->scratchpads = calloc(snapshot->scratchpad_count, sizeof(struct space_workflow_scratchpad_item));
        for (int i = 0; i < snapshot->scratchpad_count; ++i) {
            struct scratchpad *scratchpad = &g_window_manager.scratchpads[i];
            snapshot->scratchpads[i].label = strdup(scratchpad->label);
            snapshot->scratchpads[i].window_count = scratchpad->node.window_count;
        }
    }

    int window_count = 0;
    table_for (struct window *window, g_window_manager.window, {
        if (window->id) ++window_count;
    });

    snapshot->windows = calloc(window_count, sizeof(struct space_workflow_window_item));
    snapshot->window_count = 0;
    table_for (struct window *window, g_window_manager.window, {
        if (!window->id) continue;

        struct space_workflow_window_item *item = &snapshot->windows[snapshot->window_count++];
        item->wid = window->id;
        item->pid = window->application ? window->application->pid : 0;
        item->app = window->application && window->application->name ? strdup(window->application->name) : strdup("");
        item->title = window->title ? cfstring_copy(window->title) : strdup("");
        item->sid = window_space(window->id);
        item->space_index = space_manager_mission_control_index(item->sid);
    });

    return snapshot;
}

static void space_workflow_present_picker_snapshot(struct space_workflow_request *request)
{
    struct space_workflow_picker_snapshot *snapshot = space_workflow_create_picker_snapshot(request->picker_kind, request->text, request->wid);
    if (!snapshot) return;

    dispatch_async(dispatch_get_main_queue(), ^{
        command_palette_show_picker(snapshot);
    });
}

void space_workflow_destroy_picker_snapshot(struct space_workflow_picker_snapshot *snapshot)
{
    if (!snapshot) return;
    if (snapshot->spaces) {
        for (int i = 0; i < snapshot->space_count; ++i) free(snapshot->spaces[i].label);
        free(snapshot->spaces);
    }
    if (snapshot->windows) {
        for (int i = 0; i < snapshot->window_count; ++i) {
            free(snapshot->windows[i].app);
            free(snapshot->windows[i].title);
        }
        free(snapshot->windows);
    }
    free(snapshot->displays);
    if (snapshot->scratchpads) {
        for (int i = 0; i < snapshot->scratchpad_count; ++i) free(snapshot->scratchpads[i].label);
        free(snapshot->scratchpads);
    }
    free(snapshot->action_identifier);
    free(snapshot);
}

void space_workflow_handle_request(void *context)
{
    struct space_workflow_request *request = context;
    if (!request) return;
    uint64_t focus_generation = atomic_fetch_add_explicit(&g_space_workflow_focus_generation, 1, memory_order_acq_rel) + 1;

    switch (request->type) {
    case SPACE_WORKFLOW_PRESENT:
        if (request->action == COMMAND_PALETTE_NATIVE_SPACE_LAYOUT_CYCLE) {
            space_workflow_cycle_layout();
        } else {
            space_workflow_deliver_snapshot(space_workflow_create_snapshot(request->action, request->nested));
        }
        break;
    case SPACE_WORKFLOW_FOCUS: {
        if (sip_fallbacks_enabled()) { space_workflow_sip_focus(request->sid, focus_generation); break; }
        enum space_op_error result = space_manager_focus_space(request->sid);
        if (result == SPACE_OP_ERROR_SUCCESS || result == SPACE_OP_ERROR_SAME_SPACE) {
            space_workflow_deliver_result("", true, true);
        } else {
            space_workflow_deliver_result(space_workflow_error_message(result), false, false);
        }
    } break;
    case SPACE_WORKFLOW_CREATE_AND_FOCUS:
        space_workflow_begin_create(request);
        break;
    case SPACE_WORKFLOW_RELABEL:
        space_workflow_relabel(request);
        break;
    case SPACE_WORKFLOW_LAYOUT_CYCLE:
        space_workflow_cycle_layout();
        break;
    case SPACE_WORKFLOW_SET_LAYOUT: {
        uint64_t sid = space_manager_active_space();
        if (!space_is_user(sid)) {
            space_workflow_deliver_result("Cannot change the layout of a macOS fullscreen space.", false, false);
            break;
        }

        enum view_type layout = VIEW_DEFAULT;
        if (request->text) {
            if (string_equals(request->text, "bsp")) layout = VIEW_BSP;
            else if (string_equals(request->text, "stack")) layout = VIEW_STACK;
            else if (string_equals(request->text, "float")) layout = VIEW_FLOAT;
        }
        if (layout == VIEW_DEFAULT) {
            space_workflow_deliver_result("Unknown layout.", false, false);
            break;
        }

        struct view *view = space_manager_find_view(&g_space_manager, sid);
        if (view) {
            view_set_flag(view, VIEW_LAYOUT);
            space_manager_set_layout_for_space(&g_space_manager, sid, layout);
        }
        space_workflow_deliver_result("", true, true);
    } break;
    case SPACE_WORKFLOW_CREATE_TIMEOUT:
        if (space_workflow_expire_create(request->generation)) {
            space_workflow_deliver_result("Timed out while waiting for the new space.", false, false);
        }
        break;
    case SPACE_WORKFLOW_PRESENT_PICKER:
        space_workflow_present_picker_snapshot(request);
        break;
    }

    free(request->text);
    free(request);
}

void space_workflow_handle_space_created(uint64_t sid)
{
    if (!g_space_workflow_pending_create.active) return;
    if (!space_is_user(sid)) return;
    char *label = NULL;
    if (!space_workflow_take_created_label(space_display_id(sid), &label)) return;

    if (label && *label) {
        space_manager_set_label_for_space(&g_space_manager, sid, label);
    } else {
        free(label);
    }
    enum space_op_error result = space_manager_focus_space(sid);

    if (result == SPACE_OP_ERROR_SUCCESS || result == SPACE_OP_ERROR_SAME_SPACE) {
        space_workflow_deliver_result("", true, true);
    } else {
        space_workflow_deliver_result(space_workflow_error_message(result), false, false);
    }
}
