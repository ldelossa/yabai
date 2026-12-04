struct scratch_visibility_fake {
    bool hidden[SCRATCHPAD_VISIBILITY_MAX_WINDOWS];
    bool supported[SCRATCHPAD_VISIBILITY_MAX_WINDOWS];
    int writes;
    int fail_write;
    int fail_from;
    int unreadable;
    int ignore;
    bool apply_failed_write;
};

static struct scratch_visibility_fake scratch_visibility_fake_new(void)
{
    struct scratch_visibility_fake fake = {0};
    fake.unreadable = fake.ignore = -1;
    for (int i = 0; i < SCRATCHPAD_VISIBILITY_MAX_WINDOWS; ++i) fake.supported[i] = true;
    return fake;
}

static bool scratch_visibility_fake_read(void *context, size_t index, bool *hidden)
{
    struct scratch_visibility_fake *fake = context;
    if ((int)index == fake->unreadable) return false;
    *hidden = fake->hidden[index];
    return true;
}

static bool scratch_visibility_fake_can_write(void *context, size_t index)
{
    return ((struct scratch_visibility_fake *)context)->supported[index];
}

static bool scratch_visibility_fake_write(void *context, size_t index, bool hidden)
{
    struct scratch_visibility_fake *fake = context;
    ++fake->writes;
    bool failed = fake->writes == fake->fail_write || (fake->fail_from && fake->writes >= fake->fail_from);
    if ((!failed || fake->apply_failed_write) && (int)index != fake->ignore) fake->hidden[index] = hidden;
    return !failed;
}

static struct scratchpad_visibility_ops scratch_visibility_fake_ops(struct scratch_visibility_fake *fake)
{
    return (struct scratchpad_visibility_ops) {
        .context = fake,
        .read_hidden = scratch_visibility_fake_read,
        .can_write = scratch_visibility_fake_can_write,
        .write_hidden = scratch_visibility_fake_write,
    };
}

static struct scratch_visibility_fake scratch_io_fake;
static int scratch_io_sa_calls;
static int scratch_io_probes;
static int scratch_io_frames;
static int scratch_io_animations;
static int scratch_io_focuses;
static int scratch_io_selectors;
static int scratch_io_moves;
static bool scratch_io_available;
static bool scratch_io_sticky;
static uint64_t scratch_io_space;

static bool scratch_io_probe(void) { ++scratch_io_probes; return scratch_io_available; }
static bool scratch_io_can_assign(struct window *window) { return window != NULL; }
static bool scratch_io_ax_read(struct window *window, bool *hidden) { return scratch_visibility_fake_read(&scratch_io_fake, window->id - 1, hidden); }
static bool scratch_io_ax_can_write(struct window *window) { return scratch_io_fake.supported[window->id - 1]; }
static bool scratch_io_ax_write(struct window *window, bool hidden) { return scratch_visibility_fake_write(&scratch_io_fake, window->id - 1, hidden); }
static bool scratch_io_sa_read(struct window *window, bool *hidden) { ++scratch_io_sa_calls; return scratch_io_ax_read(window, hidden); }
static bool scratch_io_sa_write(struct window *window, bool hidden) { ++scratch_io_sa_calls; return scratch_io_ax_write(window, hidden); }
static CGRect scratch_io_read_frame(struct window *window) { return window->frame; }
static void scratch_io_floating(struct space_manager *sm, struct window_manager *wm, struct window *window, bool floating, bool force)
{
    (void)sm; (void)wm; (void)force;
    if (floating) window_set_flag(window, WINDOW_FLOAT);
    else window_clear_flag(window, WINDOW_FLOAT);
}
static void scratch_io_frame(struct window *window, float x, float y, float w, float h) { ++scratch_io_frames; window->frame = CGRectMake(x, y, w, h); }
static void scratch_io_animate(struct window_capture *captures, int count) { (void)captures; (void)count; ++scratch_io_animations; }
static uint64_t scratch_io_active_space(void) { return 7; }
static uint64_t scratch_io_window_space(uint32_t wid) { (void)wid; return scratch_io_space; }
static bool scratch_io_is_sticky(uint32_t wid) { (void)wid; return scratch_io_sticky; }
static uint32_t scratch_io_display(uint64_t sid) { (void)sid; return 0; }
static void scratch_io_move(uint64_t sid, struct window *window) { (void)sid; (void)window; ++scratch_io_moves; }
static void scratch_io_focus(struct window *window) { (void)window; ++scratch_io_focuses; }
static void scratch_io_selector(struct scratchpad *scratchpad, uint32_t active) { (void)scratchpad; (void)active; ++scratch_io_selectors; }
static void scratch_io_destroy_selector(struct scratchpad *scratchpad) { (void)scratchpad; ++scratch_io_selectors; }
static uint32_t *scratch_io_window_list(uint64_t sid, int *count, bool minimized) { (void)sid; (void)minimized; *count = 0; return NULL; }

static void scratch_io_restore_policy(bool *saved) { sip_fallbacks_commit(*saved); }
#define scratch_io_setup() \
    bool scratch_saved_sip __attribute__((cleanup(scratch_io_restore_policy))) = sip_fallbacks_enabled(); \
    scratch_io_setup_impl()

static void scratch_io_setup_impl(void)
{
    // Every AX fixture explicitly opts in, with scope-exit policy restoration.
    sip_fallbacks_commit(true);
    scratch_io_fake = scratch_visibility_fake_new();
    scratch_io_sa_calls = scratch_io_probes = scratch_io_frames = scratch_io_animations = 0;
    scratch_io_focuses = scratch_io_selectors = scratch_io_moves = 0;
    scratch_io_available = scratch_io_sticky = false;
    scratch_io_space = 7;
    g_scratchpad_visibility_mode = SCRATCHPAD_VISIBILITY_AX;
    g_scratchpad_io.available = scratch_io_probe;
    g_scratchpad_io.can_assign = scratch_io_can_assign;
    g_scratchpad_io.ax_read = scratch_io_ax_read;
    g_scratchpad_io.ax_can_write = scratch_io_ax_can_write;
    g_scratchpad_io.ax_write = scratch_io_ax_write;
    g_scratchpad_io.sa_read = scratch_io_sa_read;
    g_scratchpad_io.sa_write = scratch_io_sa_write;
    g_scratchpad_io.read_frame = scratch_io_read_frame;
    g_scratchpad_io.floating = scratch_io_floating;
    g_scratchpad_io.frame = scratch_io_frame;
    g_scratchpad_io.animate = scratch_io_animate;
    g_scratchpad_io.active_space = scratch_io_active_space;
    g_scratchpad_io.window_space = scratch_io_window_space;
    g_scratchpad_io.sticky = scratch_io_is_sticky;
    g_scratchpad_io.display_for_space = scratch_io_display;
    g_scratchpad_io.move = scratch_io_move;
    g_scratchpad_io.focus = scratch_io_focus;
    g_scratchpad_io.selector_update = scratch_io_selector;
    g_scratchpad_io.selector_destroy = scratch_io_destroy_selector;
    g_scratchpad_io.window_list = scratch_io_window_list;
}

TEST_FUNC(scratch_visibility_selection_and_pinning, {
    TEST_CHECK(scratchpad_visibility_select(SCRATCHPAD_VISIBILITY_AUTO, SCRATCHPAD_VISIBILITY_AUTO, true, false), SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(scratchpad_visibility_select(SCRATCHPAD_VISIBILITY_AUTO, SCRATCHPAD_VISIBILITY_AUTO, true, true), SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(scratchpad_visibility_select(SCRATCHPAD_VISIBILITY_AX, SCRATCHPAD_VISIBILITY_AUTO, true, true), SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(scratchpad_visibility_select(SCRATCHPAD_VISIBILITY_SA, SCRATCHPAD_VISIBILITY_AUTO, true, false), SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(scratchpad_visibility_select(SCRATCHPAD_VISIBILITY_AX, SCRATCHPAD_VISIBILITY_SA, false, false), SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(scratchpad_visibility_select(SCRATCHPAD_VISIBILITY_AUTO, SCRATCHPAD_VISIBILITY_AX, false, true), SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(scratchpad_visibility_select(SCRATCHPAD_VISIBILITY_AUTO, SCRATCHPAD_VISIBILITY_SA, true, false), SCRATCHPAD_VISIBILITY_AX);
    test_sa_query_available = true;
    test_sa_query_version_match = true;
    test_sa_attributes = 0;
    g_sa_error = SA_ERROR_CAPABILITY;
    g_sa_missing_attributes = 17;
    TEST_CHECK(scripting_addition_available_with_query(test_sa_query), true);
    TEST_CHECK(g_sa_error, SA_ERROR_CAPABILITY);
    TEST_CHECK(g_sa_missing_attributes, 17);
    test_sa_query_version_match = false;
    TEST_CHECK(scripting_addition_available_with_query(test_sa_query), false);
    test_sa_query_available = false;
    TEST_CHECK(scripting_addition_available_with_query(test_sa_query), false);
    g_sa_error = SA_ERROR_NONE;
    g_sa_missing_attributes = 0;
})

TEST_FUNC(scratch_visibility_transaction_and_noops, {
    struct scratch_visibility_fake fake = scratch_visibility_fake_new();
    struct scratchpad_visibility_ops ops = scratch_visibility_fake_ops(&fake);
    fake.hidden[1] = true;
    struct scratchpad_visibility_result applied = scratchpad_visibility_apply(&ops, 3, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_OK);
    TEST_CHECK(applied.all_hidden, true);
    TEST_CHECK(applied.all_visible, false);
    TEST_CHECK(fake.writes, 2);
    applied = scratchpad_visibility_apply(&ops, 3, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_OK);
    TEST_CHECK(fake.writes, 2);
    applied = scratchpad_visibility_apply(&ops, 3, false);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_OK);
    TEST_CHECK(applied.all_visible, true);
    TEST_CHECK(fake.writes, 5);
    // Non-members (including other windows in the same app) are never touched.
    TEST_CHECK(fake.hidden[3], false);
    ops.reapply = true;
    applied = scratchpad_visibility_apply(&ops, 3, false);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_OK);
    TEST_CHECK(fake.writes, 8);
    applied = scratchpad_visibility_apply(&ops, 0, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_INVALID);
    applied = scratchpad_visibility_apply(&ops, SCRATCHPAD_VISIBILITY_MAX_WINDOWS + 1, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_INVALID);
    TEST_CHECK(fake.writes, 8);
})

TEST_FUNC(scratch_visibility_preflight_and_rollback, {
    struct scratch_visibility_fake fake = scratch_visibility_fake_new();
    struct scratchpad_visibility_ops ops = scratch_visibility_fake_ops(&fake);
    fake.supported[2] = false;
    struct scratchpad_visibility_result applied = scratchpad_visibility_apply(&ops, 3, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_UNSUPPORTED);
    TEST_CHECK(fake.writes, 0);
    fake.supported[2] = true;
    fake.unreadable = 2;
    applied = scratchpad_visibility_apply(&ops, 3, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_READ_FAILED);
    TEST_CHECK(fake.writes, 0);
    fake.unreadable = -1;
    fake.fail_write = 2;
    fake.apply_failed_write = true;
    applied = scratchpad_visibility_apply(&ops, 3, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_WRITE_FAILED);
    TEST_CHECK(applied.rollback_failed, false);
    TEST_CHECK(applied.all_visible, true);
    TEST_CHECK(fake.hidden[0], false);
    TEST_CHECK(fake.hidden[1], false);
    TEST_CHECK(fake.hidden[2], false);
    TEST_CHECK(fake.writes, 4);
    fake = scratch_visibility_fake_new();
    fake.ignore = 1;
    applied = scratchpad_visibility_apply(&ops, 3, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_NOT_OBSERVED);
    TEST_CHECK(applied.rollback_failed, false);
    TEST_CHECK(applied.all_visible, true);
    fake = scratch_visibility_fake_new();
    fake.fail_from = 2;
    applied = scratchpad_visibility_apply(&ops, 3, true);
    TEST_CHECK(applied.error, SCRATCHPAD_VISIBILITY_WRITE_FAILED);
    TEST_CHECK(applied.rollback_failed, true);
    TEST_CHECK(applied.all_visible, false);
    TEST_CHECK(applied.all_hidden, false);
})

TEST_FUNC(scratch_visibility_native_ax_roundtrip, {
    __typeof__(g_scratchpad_io) saved_io = g_scratchpad_io;
    enum scratchpad_visibility_backend saved_mode = g_scratchpad_visibility_mode;
    float saved_duration = g_window_manager.window_animation_duration;
    scratch_io_setup();
    g_window_manager.window_animation_duration = 1.0f;
    struct window_manager wm = {0};
    struct scratchpad scratchpad = {0};
    struct window first = {0};
    struct window second = {0};
    first.id = 1;
    first.frame = CGRectMake(100, 200, 400, 300);
    second.id = 2;
    second.frame = CGRectMake(500, 400, 900, 600);
    scratchpad.label = "fixture";
    scratchpad.visibility_backend = SCRATCHPAD_VISIBILITY_AX;
    scratch_stack_test_add_member(&scratchpad, &first);
    scratch_stack_test_add_member(&scratchpad, &second);
    TEST_CHECK(scratchpad_hide(&wm, &scratchpad), true);
    TEST_CHECK(scratchpad.visible, false);
    TEST_CHECK(scratch_io_fake.hidden[0], true);
    TEST_CHECK(scratch_io_fake.hidden[1], true);
    TEST_CHECK(window_check_flag(&first, WINDOW_MINIMIZE), true);
    TEST_CHECK(scratchpad_present(&wm, &scratchpad, &first), true);
    TEST_CHECK(scratchpad.visible, true);
    TEST_CHECK(scratch_io_frames, 2);
    TEST_CHECK(scratch_io_animations, 0);
    TEST_CHECK(scratch_io_probes, 0);
    TEST_CHECK(scratch_io_sa_calls, 0);
    TEST_CHECK(scratch_io_moves, 0);
    TEST_CHECK((int)second.frame.size.width, 400);
    TEST_CHECK((int)scratchpad.members[1].restore_frame.size.width, 900);
    TEST_CHECK(scratchpad.node.window_order[0], 1);
    TEST_CHECK(scratch_io_fake.hidden[2], false);
    int focuses = scratch_io_focuses;
    int selectors = scratch_io_selectors;
    scratch_io_fake.supported[1] = false;
    TEST_CHECK(scratchpad_hide(&wm, &scratchpad), false);
    TEST_CHECK(scratchpad.visible, true);
    TEST_CHECK(scratch_io_focuses, focuses);
    TEST_CHECK(scratch_io_selectors, selectors);
    TEST_CHECK(strstr(window_manager_scratchpad_error(), "support") != NULL, true);
    scratch_io_fake.supported[1] = true;
    scratch_io_fake.fail_write = scratch_io_fake.writes + 2;
    scratch_io_fake.apply_failed_write = true;
    TEST_CHECK(scratchpad_hide(&wm, &scratchpad), false);
    TEST_CHECK(scratchpad.visible, true);
    TEST_CHECK(scratch_io_fake.hidden[0], false);
    TEST_CHECK(scratch_io_fake.hidden[1], false);
    TEST_CHECK(scratch_io_focuses, focuses);
    TEST_CHECK(scratch_io_selectors, selectors);
    scratch_io_fake.fail_write = 0;
    for (int i = 0; i < 10; ++i) {
        TEST_CHECK(scratchpad_hide(&wm, &scratchpad), true);
        TEST_CHECK(scratchpad_present(&wm, &scratchpad, &first), true);
    }
    TEST_CHECK(scratch_io_sa_calls, 0);
    TEST_CHECK(scratch_io_animations, 0);
    TEST_CHECK(scratchpad.node.window_count, 2);
    TEST_CHECK((int)scratchpad.members[1].restore_frame.size.width, 900);
    free(wm.scratchpad_active_label);
    buf_free(scratchpad.members);
    g_scratchpad_io = saved_io;
    g_scratchpad_visibility_mode = saved_mode;
    g_window_manager.window_animation_duration = saved_duration;
})

TEST_FUNC(scratch_visibility_native_policy_and_spaces, {
    __typeof__(g_scratchpad_io) saved_io = g_scratchpad_io;
    enum scratchpad_visibility_backend saved_mode = g_scratchpad_visibility_mode;
    scratch_io_setup();
    struct window_manager wm = {0};
    struct scratchpad scratchpad = {0};
    struct window window = {0};
    window.id = 1;
    window.frame = CGRectMake(100, 200, 400, 300);
    scratchpad.label = "fixture";
    scratch_stack_test_add_member(&scratchpad, &window);
    g_scratchpad_visibility_mode = SCRATCHPAD_VISIBILITY_AUTO;
    TEST_CHECK(scratchpad_hide(&wm, &scratchpad), true);
    TEST_CHECK(scratchpad.visibility_backend, SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(scratch_io_probes, 0);
    TEST_CHECK(scratch_io_sa_calls, 0);
    scratch_io_available = true;
    TEST_CHECK(scratchpad_present(&wm, &scratchpad, &window), true);
    TEST_CHECK(scratchpad.visibility_backend, SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(scratch_io_probes, 0);
    TEST_CHECK(scratch_io_sa_calls, 0);
    // Only the authoritative global mode changes backend, after restoration.
    buf_push(wm.scratchpads, scratchpad);
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), true);
    scratchpad = wm.scratchpads[0];
    buf_free(wm.scratchpads);
    wm.scratchpads = NULL;
    TEST_CHECK(window_manager_scratchpad_visibility(), SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(window_manager_set_scratchpad_visibility(&wm, SCRATCHPAD_VISIBILITY_AX), false);
    TEST_CHECK(scratchpad_hide(&wm, &scratchpad), true);
    TEST_CHECK(scratchpad.visibility_backend, SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(scratch_io_sa_calls > 0, true);
    scratch_io_available = false;
    int writes = scratch_io_fake.writes;
    TEST_CHECK(scratchpad_present(&wm, &scratchpad, &window), false);
    TEST_CHECK(scratchpad.visibility_backend, SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(scratch_io_fake.writes, writes);
    TEST_CHECK(strstr(window_manager_scratchpad_error(), "Previously SA-hidden") != NULL, true);
    buf_push(wm.scratchpads, scratchpad);
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, true), false);
    TEST_CHECK(sip_fallbacks_enabled(), false);
    TEST_CHECK(window_manager_set_scratchpad_visibility(&wm, SCRATCHPAD_VISIBILITY_AX), false);
    TEST_CHECK(g_scratchpad_visibility_mode, SCRATCHPAD_VISIBILITY_AUTO);
    buf_free(wm.scratchpads);
    wm.scratchpads = NULL;
    scratch_io_available = true;
    TEST_CHECK(scratchpad_present(&wm, &scratchpad, &window), true);
    buf_push(wm.scratchpads, scratchpad);
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, true), true);
    scratchpad = wm.scratchpads[0];
    buf_free(wm.scratchpads);
    wm.scratchpads = NULL;
    writes = scratch_io_fake.writes;
    // Cross-Space refusal still precedes movement/visibility/focus effects.
    scratch_io_space = 8;
    int focuses = scratch_io_focuses;
    TEST_CHECK(scratchpad_present(&wm, &scratchpad, &window), false);
    TEST_CHECK(scratch_io_fake.writes, writes);
    TEST_CHECK(scratch_io_moves, 0);
    TEST_CHECK(scratch_io_focuses, focuses);
    TEST_CHECK(strstr(window_manager_scratchpad_error(), "original Space") != NULL, true);
    scratch_io_sticky = true;
    TEST_CHECK(scratchpad_present(&wm, &scratchpad, &window), true);
    TEST_CHECK(scratch_io_moves, 0);
    TEST_CHECK(scratchpad.visible, true);
    buf_push(wm.scratchpads, scratchpad);
    TEST_CHECK(window_manager_set_scratchpad_visibility(&wm, SCRATCHPAD_VISIBILITY_SA), false);
    TEST_CHECK(wm.scratchpads[0].visibility_backend, SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(window_manager_set_scratchpad_visibility(&wm, SCRATCHPAD_VISIBILITY_AX), true);
    TEST_CHECK(wm.scratchpads[0].visibility_backend, SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(window_manager_set_scratchpad_visibility(&wm, SCRATCHPAD_VISIBILITY_AUTO), true);
    TEST_CHECK(window_manager_scratchpad_visibility(), SCRATCHPAD_VISIBILITY_AX);
    buf_free(wm.scratchpads);
    free(wm.scratchpad_active_label);
    buf_free(scratchpad.members);
    g_scratchpad_io = saved_io;
    g_scratchpad_visibility_mode = saved_mode;
})

static void scratch_io_free_manager(struct window_manager *wm)
{
    for (int i = 0; i < buf_len(wm->scratchpads); ++i) {
        free(wm->scratchpads[i].label);
        buf_free(wm->scratchpads[i].members);
    }
    buf_free(wm->scratchpads);
    free(wm->scratchpad_active_label);
}

TEST_FUNC(scratch_visibility_native_events_and_destroy, {
    __typeof__(g_scratchpad_io) saved_io = g_scratchpad_io;
    enum scratchpad_visibility_backend saved_mode = g_scratchpad_visibility_mode;
    scratch_io_setup();
    struct window_manager wm = {0};
    struct window first = {0};
    struct window second = {0};
    first.id = 1;
    first.frame = CGRectMake(100, 200, 400, 300);
    second.id = 2;
    second.frame = CGRectMake(300, 200, 900, 500);
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &first, strdup("fixture"), SCRATCHPAD_ASSIGN_RULE), true);
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &second, strdup("fixture"), SCRATCHPAD_ASSIGN_RULE), true);
    struct scratchpad *scratchpad = &wm.scratchpads[0];
    TEST_CHECK(scratchpad_hide(&wm, scratchpad), true);
    int writes = scratch_io_fake.writes;
    int frames = scratch_io_frames;
    uint32_t mru = scratchpad->node.window_order[0];
    TEST_CHECK(window_manager_scratchpad_minimize_event_is_current(&wm, &first, false), false);
    TEST_CHECK(window_manager_scratchpad_handle_minimize_event(&wm, &first, false), true);
    TEST_CHECK(window_manager_scratchpad_handle_window_ordered(&wm, &first), true);
    TEST_CHECK(window_manager_scratchpad_handle_window_focused(&wm, &first), true);
    TEST_CHECK(window_manager_scratchpad_window_frame_changed(&wm, &first, CGRectMake(0, 0, 1, 1)), true);
    TEST_CHECK(scratch_io_fake.writes, writes);
    TEST_CHECK(scratch_io_frames, frames);
    TEST_CHECK(scratchpad->node.window_order[0], mru);
    TEST_CHECK((int)scratchpad->node.area.w, 400);
    TEST_CHECK(scratchpad->visible, false);
    TEST_CHECK(window_check_flag(&first, WINDOW_MINIMIZE), true);
    // Genuine Dock restore restores the siblings without feeding back through
    // the legacy forced-show path. Delayed minimize events cannot undo it.
    scratch_io_fake.hidden[0] = false;
    TEST_CHECK(window_manager_scratchpad_minimize_event_is_current(&wm, &first, false), true);
    TEST_CHECK(window_manager_scratchpad_handle_minimize_event(&wm, &first, false), true);
    TEST_CHECK(scratch_io_fake.hidden[1], false);
    TEST_CHECK(scratchpad->visible, true);
    TEST_CHECK(window_manager_scratchpad_minimize_event_is_current(&wm, &second, true), false);
    TEST_CHECK(window_manager_scratchpad_handle_minimize_event(&wm, &second, true), true);
    TEST_CHECK(window_check_flag(&second, WINDOW_MINIMIZE), false);
    TEST_CHECK(scratchpad->visible, true);
    scratch_io_fake.hidden[0] = true;
    TEST_CHECK(window_manager_scratchpad_handle_minimize_event(&wm, &first, true), true);
    TEST_CHECK(scratchpad->visible, false);
    scratch_io_fake.unreadable = 0;
    TEST_CHECK(window_manager_remove_scratchpad_for_window(&wm, &first, false), true);
    TEST_CHECK(first.scratchpad == NULL, true);
    TEST_CHECK(scratchpad->node.window_count, 1);
    TEST_CHECK(scratchpad->node.window_order[0], 2);
    TEST_CHECK(scratchpad->visible, true);
    TEST_CHECK(scratch_io_sa_calls, 0);
    TEST_CHECK(scratch_io_animations, 0);
    scratch_io_free_manager(&wm);
    g_scratchpad_io = saved_io;
    g_scratchpad_visibility_mode = saved_mode;
})

TEST_FUNC(scratch_visibility_native_assignment_removal_recovery, {
    __typeof__(g_scratchpad_io) saved_io = g_scratchpad_io;
    enum scratchpad_visibility_backend saved_mode = g_scratchpad_visibility_mode;
    struct window_manager saved_global = g_window_manager;
    scratch_io_setup();
    struct window_manager wm = {0};
    struct window first = {0};
    struct window second = {0};
    struct window third = {0};
    first.id = 1;
    first.frame = CGRectMake(100, 200, 400, 300);
    second.id = 2;
    second.frame = CGRectMake(400, 300, 900, 600);
    third.id = 3;
    third.frame = CGRectMake(600, 500, 500, 400);
    scratch_io_fake.supported[0] = false;
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &first, strdup("fixture"), SCRATCHPAD_ASSIGN_RULE), false);
    TEST_CHECK(buf_len(wm.scratchpads), 0);
    TEST_CHECK(first.scratchpad == NULL, true);
    TEST_CHECK(window_check_flag(&first, WINDOW_FLOAT), false);
    scratch_io_fake.supported[0] = true;
    scratch_io_space = 8;
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &first, strdup("fixture"), SCRATCHPAD_ASSIGN_RULE), false);
    TEST_CHECK(buf_len(wm.scratchpads), 0);
    TEST_CHECK(scratch_io_fake.writes, 0);
    TEST_CHECK(scratch_io_frames, 0);
    scratch_io_space = 7;
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &first, strdup("fixture"), SCRATCHPAD_ASSIGN_RULE), true);
    TEST_CHECK(window_manager_hide_scratchpad_by_label(&wm, "fixture"), true);
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &second, strdup("fixture"), SCRATCHPAD_ASSIGN_RULE), true);
    TEST_CHECK(scratch_io_fake.hidden[1], true);
    TEST_CHECK(wm.scratchpads[0].node.window_count, 2);
    TEST_CHECK((int)wm.scratchpads[0].members[1].restore_frame.size.width, 900);
    scratch_io_fake.fail_write = scratch_io_fake.writes + 1;
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &third, strdup("fixture"), SCRATCHPAD_ASSIGN_RULE), false);
    TEST_CHECK(third.scratchpad == NULL, true);
    TEST_CHECK(window_check_flag(&third, WINDOW_FLOAT), false);
    TEST_CHECK(wm.scratchpads[0].node.window_count, 2);
    TEST_CHECK(scratch_io_fake.hidden[2], false);
    TEST_CHECK(strstr(window_manager_scratchpad_error(), "Assignment rolled back") != NULL, true);
    scratch_io_fake.unreadable = 1;
    TEST_CHECK(window_manager_remove_scratchpad_for_window(&wm, &second, true), false);
    TEST_CHECK(second.scratchpad != NULL, true);
    scratch_io_fake.unreadable = -1;
    TEST_CHECK(window_manager_remove_scratchpad_for_window(&wm, &second, true), true);
    TEST_CHECK(second.scratchpad == NULL, true);
    TEST_CHECK(scratch_io_fake.hidden[1], false);
    TEST_CHECK(window_check_flag(&second, WINDOW_FLOAT), false);
    TEST_CHECK((int)second.frame.size.width, 900);
    TEST_CHECK(wm.scratchpads[0].node.window_count, 1);
    scratch_io_fake.hidden[1] = scratch_io_fake.hidden[2] = true;
    g_window_manager = wm;
    TEST_CHECK(window_manager_scratchpad_recover_windows(), true);
    wm = g_window_manager;
    g_window_manager = saved_global;
    TEST_CHECK(scratch_io_fake.hidden[0], false);
    TEST_CHECK(scratch_io_fake.hidden[1], true);
    TEST_CHECK(scratch_io_fake.hidden[2], true);
    TEST_CHECK(scratch_io_probes, 0);
    TEST_CHECK(scratch_io_sa_calls, 0);
    TEST_CHECK(scratch_io_animations, 0);
    scratch_io_free_manager(&wm);
    g_scratchpad_io = saved_io;
    g_scratchpad_visibility_mode = saved_mode;
})

TEST_FUNC(scratch_visibility_config_and_palette_failure, {
    __typeof__(g_scratchpad_io) saved_io = g_scratchpad_io;
    enum scratchpad_visibility_backend saved_mode = g_scratchpad_visibility_mode;
    struct window_manager saved_global = g_window_manager;
    scratch_io_setup();
    g_window_manager = (struct window_manager){0};
    g_scratchpad_visibility_mode = SCRATCHPAD_VISIBILITY_AUTO;
    table_init(&g_window_manager.window, 16, hash_wm, compare_wm);
    struct window window = {0};
    window.id = 1;
    table_add(&g_window_manager.window, &window.id, &window);
    FILE *rsp = tmpfile();
    TEST_CHECK(rsp != NULL, true);
    if (rsp) {
        struct token domain = {0};
        domain.text = "config";
        domain.length = 6;
        char set[] = "scratchpad_visibility\0accessibility\0";
        char query[] = "scratchpad_visibility\0";
        handle_domain_config(rsp, domain, set);
        handle_domain_config(rsp, domain, query);
        scratch_io_fake.supported[0] = false;
        // Native action must not double-free the label consumed on failure.
        command_palette_execute_scratchpad_add(rsp, false, "fixture", window.id);
        command_palette_execute_scratchpad_show(rsp, false, "missing");
        fflush(rsp);
        rewind(rsp);
        char output[2048] = {0};
        fread(output, 1, sizeof(output) - 1, rsp);
        TEST_CHECK(strstr(output, "accessibility\n") != NULL, true);
        TEST_CHECK(strstr(output, "Accessibility minimization") != NULL, true);
        TEST_CHECK(strstr(output, "Unknown scratch stack 'missing'") != NULL, true);
        fclose(rsp);
    }
    TEST_CHECK(window_manager_scratchpad_visibility(), SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(scratch_io_sa_calls, 0);
    table_free(&g_window_manager.window);
    scratch_io_free_manager(&g_window_manager);
    g_window_manager = saved_global;
    g_scratchpad_io = saved_io;
    g_scratchpad_visibility_mode = saved_mode;
})

TEST_FUNC(scratch_visibility_transfer_failure_preserves_original, {
    __typeof__(g_scratchpad_io) saved_io = g_scratchpad_io;
    enum scratchpad_visibility_backend saved_mode = g_scratchpad_visibility_mode;
    scratch_io_setup();
    struct window_manager wm = {0};
    struct window first = {0};
    struct window second = {0};
    first.id = 1;
    first.frame = CGRectMake(100, 200, 400, 300);
    second.id = 2;
    second.frame = CGRectMake(400, 300, 900, 600);
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &first, strdup("origin"), SCRATCHPAD_ASSIGN_RULE), true);
    wm.scratchpads[0].members[0].restore_frame = CGRectMake(10, 20, 1000, 800);
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &second, strdup("target"), SCRATCHPAD_ASSIGN_RULE), true);
    TEST_CHECK(window_manager_hide_scratchpad_by_label(&wm, "target"), true);
    scratch_io_fake.fail_write = scratch_io_fake.writes + 1;
    TEST_CHECK(window_manager_assign_scratchpad_for_window(&wm, &first, strdup("target"), SCRATCHPAD_ASSIGN_PALETTE), false);
    TEST_CHECK(first.scratchpad != NULL, true);
    if (first.scratchpad) TEST_CHECK(strcmp(first.scratchpad, "origin"), 0);
    struct scratchpad *origin = window_manager_find_scratchpad_by_label(&wm, "origin");
    TEST_CHECK(origin != NULL, true);
    if (origin) {
        TEST_CHECK(origin->node.window_count, 1);
        TEST_CHECK((int)origin->members[0].restore_frame.size.width, 1000);
        TEST_CHECK(origin->visible, true);
    }
    TEST_CHECK(scratch_io_fake.hidden[0], false);
    TEST_CHECK(scratch_io_fake.hidden[1], true);
    TEST_CHECK(buf_len(wm.scratchpads), 2);
    TEST_CHECK(scratch_io_sa_calls, 0);
    scratch_io_free_manager(&wm);
    g_scratchpad_io = saved_io;
    g_scratchpad_visibility_mode = saved_mode;
})
