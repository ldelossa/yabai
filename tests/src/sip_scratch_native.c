// Exercise the real native transaction adapter with every external effect replaced.
// The AX discovery/bridged dispatch implementations themselves remain compile-only.
static struct sip_focus_world sip_scratch_native_test_world;
static uint64_t sip_scratch_native_test_spaces[3];
static bool sip_scratch_native_test_capture(struct sip_focus_world *world) { *world = sip_scratch_native_test_world; return true; }
static uint64_t sip_scratch_native_test_space(uint32_t wid) { assert(wid > 0 && wid <= 3); return sip_scratch_native_test_spaces[wid - 1]; }
static void sip_scratch_native_test_clamp(struct scratchpad *stack, uint32_t display) { (void)stack; (void)display; }
static bool sip_scratch_native_test_move(void *context, uint64_t target, const uint32_t *ids, size_t count)
{
    (void)context; (void)target; (void)ids; (void)count;
    ++scratch_io_moves;
    return true;
}
struct sip_scratch_native_fixture {
    struct window_manager wm;
    __typeof__(g_scratchpad_io) io;
    __typeof__(g_sip_scratch_world) world;
    __typeof__(g_sip_scratch_clamp) clamp;
    enum scratchpad_visibility_backend visibility;
    bool mode;
    struct application application;
    struct window windows[2];
    struct sip_scratch_native_context *context;
    struct sip_scratch_controller controller;
    struct sip_scratch_fake result;
};
static void sip_scratch_native_test_setup(struct sip_scratch_native_fixture *fixture)
{
    assert(!sip_fallbacks_busy());
    fixture->wm = g_window_manager;
    fixture->io = g_scratchpad_io;
    fixture->world = g_sip_scratch_world;
    fixture->clamp = g_sip_scratch_clamp;
    fixture->visibility = g_scratchpad_visibility_mode;
    fixture->mode = sip_fallbacks_enabled();
    scratch_io_setup_impl();
    scratch_io_available = true; // Available SA must still receive no feature requests.
    g_sip_scratch_world = sip_scratch_native_test_capture;
    g_sip_scratch_clamp = sip_scratch_native_test_clamp;
    g_scratchpad_io.window_space = sip_scratch_native_test_space;
    g_window_manager = (struct window_manager){0};
    table_init(&g_window_manager.window, 16, hash_wm, compare_wm);
    sip_scratch_native_test_world = sip_test_world();
    fixture->application.pid = 900001;
    fixture->application.psn.lowLongOfPSN = 1;
    struct scratchpad stack = {0};
    stack.label = strdup("fixture");
    stack.visibility_backend = SCRATCHPAD_VISIBILITY_AX;
    stack.operation_pending = true;
    fixture->context = calloc(1, sizeof(*fixture->context));
    fixture->context->label = strdup("fixture");
    fixture->context->count = 2;
    fixture->context->primary = 1;
    for (size_t i = 0; i < 2; ++i) {
        struct window *window = &fixture->windows[i];
        window->id = (uint32_t)i + 1;
        window->application = &fixture->application;
        window->ref = (AXUIElementRef)(i ? CFSTR("synthetic-second") : CFSTR("synthetic-first"));
        window->scratchpad = strdup("fixture");
        window->frame = CGRectMake(100, 200, i ? 900 : 400, 300);
        scratch_stack_test_add_member(&stack, window);
        table_add(&g_window_manager.window, &window->id, window);
        struct sip_scratch_native_member *saved = &fixture->context->members[i];
        saved->wid = window->id;
        saved->pid = fixture->application.pid;
        saved->psn = fixture->application.psn;
        saved->address = (uintptr_t)window;
        saved->identity = (AXUIElementRef)CFRetain(window->ref);
        saved->bounded = (AXUIElementRef)CFRetain(window->ref);
        scratch_io_fake.hidden[i] = true;
        sip_scratch_native_test_spaces[i] = 20;
    }
    sip_scratch_native_test_spaces[2] = 20;
    buf_push(g_window_manager.scratchpads, stack);
    g_window_manager.window_animation_duration = 2.0f;
}
static enum sip_scratch_result sip_scratch_native_test_begin(struct sip_scratch_native_fixture *fixture)
{
    struct sip_scratch_ops ops = { .context = fixture->context, .reapply = true, .now = sip_scratch_native_now,
        .capture = sip_scratch_native_capture, .move = sip_scratch_native_test_move, .write = sip_scratch_native_write,
        .commit = sip_scratch_native_commit, .release = sip_scratch_native_release };
    return sip_scratch_begin(&fixture->controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fixture->result);
}
static void sip_scratch_native_test_cleanup(struct sip_scratch_native_fixture *fixture)
{
    if (fixture->controller.active) {
        ++sip_scratch_native_test_world.input;
        sip_scratch_observe(&fixture->controller, fixture->controller.generation);
        fixture->controller.deadline = 0;
        sip_scratch_observe(&fixture->controller, fixture->controller.generation);
    }
    assert(!fixture->controller.active);
    for (int i = 0; i < buf_len(g_window_manager.scratchpads); ++i) {
        free(g_window_manager.scratchpads[i].label);
        buf_free(g_window_manager.scratchpads[i].members);
    }
    buf_free(g_window_manager.scratchpads);
    free(g_window_manager.scratchpad_active_label);
    table_free(&g_window_manager.window);
    for (int i = 0; i < 2; ++i) free(fixture->windows[i].scratchpad);
    g_window_manager = fixture->wm;
    g_scratchpad_io = fixture->io;
    g_sip_scratch_world = fixture->world;
    g_sip_scratch_clamp = fixture->clamp;
    g_scratchpad_visibility_mode = fixture->visibility;
    sip_fallbacks_commit(fixture->mode);
}

TEST_FUNC(sip_scratch_native_commit_waits_and_preserves_restore_frames, {
    struct sip_scratch_native_fixture fixture = {0};
    sip_scratch_native_test_setup(&fixture);
    TEST_CHECK(sip_scratch_native_test_begin(&fixture), SIP_SCRATCH_PENDING);
    TEST_CHECK(scratch_io_moves, 1);
    TEST_CHECK(scratch_io_frames + scratch_io_focuses + scratch_io_fake.writes, 0);
    sip_scratch_observe(&fixture.controller, fixture.controller.generation);
    TEST_CHECK(scratch_io_frames + scratch_io_focuses + scratch_io_fake.writes, 0);
    sip_scratch_native_test_spaces[0] = sip_scratch_native_test_spaces[1] = 3;
    sip_scratch_observe(&fixture.controller, fixture.controller.generation);
    TEST_CHECK(scratch_io_fake.writes, 2);
    TEST_CHECK(scratch_io_frames + scratch_io_focuses, 0);
    sip_scratch_observe(&fixture.controller, fixture.controller.generation);
    TEST_CHECK(fixture.result.success, true);
    TEST_CHECK(fixture.result.completions, 1);
    TEST_CHECK(scratch_io_frames, 2);
    TEST_CHECK(scratch_io_focuses, 1);
    TEST_CHECK(scratch_io_sa_calls + scratch_io_probes + scratch_io_animations, 0);
    struct scratchpad *stack = &g_window_manager.scratchpads[0];
    TEST_CHECK(stack->node.window_order[0], 1);
    TEST_CHECK(stack->visible, true);
    TEST_CHECK(stack->operation_pending || stack->operation_failed, false);
    TEST_CHECK(stack->node.window_count, 2);
    TEST_CHECK((int)stack->members[1].restore_frame.size.width, 900);
    TEST_CHECK(scratch_io_fake.hidden[2], false);
    TEST_CHECK(sip_scratch_native_test_spaces[2] == 20, true);
    TEST_CHECK((int)g_window_manager.window_animation_duration, 2);
    sip_scratch_native_test_cleanup(&fixture);
})

TEST_FUNC(sip_scratch_native_reused_identity_and_late_events_are_fenced, {
    struct sip_scratch_native_fixture fixture = {0};
    sip_scratch_native_test_setup(&fixture);
    TEST_CHECK(sip_scratch_native_test_begin(&fixture), SIP_SCRATCH_PENDING);
    struct scratchpad *stack = &g_window_manager.scratchpads[0];
    TEST_CHECK(window_manager_scratchpad_handle_window_focused(&g_window_manager, &fixture.windows[0]), true);
    TEST_CHECK(window_manager_scratchpad_window_frame_changed(&g_window_manager, &fixture.windows[0], CGRectZero), true);
    TEST_CHECK(stack->node.window_order[0], 2);
    TEST_CHECK((int)stack->node.area.w, 400);
    fixture.windows[0].ref = (AXUIElementRef)CFSTR("reused-identity");
    sip_scratch_observe(&fixture.controller, fixture.controller.generation);
    TEST_CHECK(fixture.result.completions, 1);
    TEST_CHECK(fixture.result.success, false);
    TEST_CHECK(stack->operation_failed, true);
    TEST_CHECK(stack->operation_pending, false);
    TEST_CHECK(window_manager_scratchpad_handle_window_ordered(&g_window_manager, &fixture.windows[0]), true);
    TEST_CHECK(window_manager_scratchpad_handle_minimize_event(&g_window_manager, &fixture.windows[0], false), true);
    TEST_CHECK(window_manager_scratchpad_minimize_event_is_current(&g_window_manager, &fixture.windows[0], false), false);
    TEST_CHECK(window_manager_scratchpad_handle_window_focused(&g_window_manager, &fixture.windows[0]), true);
    TEST_CHECK(window_manager_scratchpad_window_frame_changed(&g_window_manager, &fixture.windows[0], CGRectZero), true);
    TEST_CHECK(scratch_io_frames + scratch_io_focuses + scratch_io_fake.writes + scratch_io_sa_calls, 0);
    TEST_CHECK(stack->node.window_order[0], 2);
    TEST_CHECK((int)stack->node.area.w, 400);
    TEST_CHECK((int)stack->members[1].restore_frame.size.width, 900);
    TEST_CHECK(stack->node.window_count, 2);
    TEST_CHECK(window_manager_set_sip_fallbacks(&g_window_manager, false), false);
    sip_scratch_native_test_cleanup(&fixture);
})
