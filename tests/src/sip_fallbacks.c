#define SIP_TEST_POLICY bool sip_saved __attribute__((cleanup(scratch_io_restore_policy))) = sip_fallbacks_enabled()

static uint32_t sip_test_csr_flags;
static int sip_test_csr_result;

static int sip_test_read_csr(uint32_t *config)
{
    *config = sip_test_csr_flags;
    return sip_test_csr_result;
}

TEST_FUNC(sip_policy_startup_csr_detection, {
    SIP_TEST_POLICY;
    bool old_auto = sip_fallbacks_auto_enabled();
    const uint32_t required = CSR_ALLOW_UNRESTRICTED_FS | CSR_ALLOW_TASK_FOR_PID;
    sip_test_csr_result = 0;
    for (uint32_t flags = 0; flags <= 7; ++flags) {
        sip_test_csr_flags = flags;
        bool blocked = (flags & required) != required;
        sip_fallbacks_initialize(scripting_addition_is_sip_friendly_with_query(sip_test_read_csr));
        TEST_CHECK(sip_fallbacks_auto_enabled() == blocked, true);
        TEST_CHECK(sip_fallbacks_enabled() == blocked, true);
        enum sip_fallback_backend focus = blocked ? SIP_BACKEND_MISSION_CONTROL : SIP_BACKEND_NATIVE;
        enum sip_fallback_backend visibility = blocked ? SIP_BACKEND_AX : SIP_BACKEND_NATIVE;
        TEST_CHECK(sip_fallbacks_backend(SIP_FEATURE_SPACE_FOCUS), focus);
        TEST_CHECK(sip_fallbacks_backend(SIP_FEATURE_SCRATCH_VISIBILITY), visibility);
        TEST_CHECK(sip_fallbacks_backend(SIP_FEATURE_FRAME), visibility);
    }
    sip_test_csr_flags = required;
    sip_test_csr_result = -1; // Even a failed query that writes permissive bits is not trusted.
    sip_fallbacks_initialize(scripting_addition_is_sip_friendly_with_query(sip_test_read_csr));
    TEST_CHECK(sip_fallbacks_enabled(), true);
    TEST_CHECK(sip_fallbacks_auto_enabled(), true);
    sip_fallbacks_initialize(!old_auto);
})

static int sip_test_transports;
static bool sip_test_transport_result;
static bool sip_test_transport(char *bytes, int length)
{
    (void)bytes; (void)length;
    ++sip_test_transports;
    return sip_test_transport_result;
}

static int sip_test_all_sa_requests(void)
{
    int accepted = 0;
    uint32_t windows[2];
    windows[0] = 1;
    windows[1] = 2;
    struct window_animation animation = {0};
    accepted += scripting_addition_create_space(0);
    accepted += scripting_addition_destroy_space(0);
    accepted += scripting_addition_focus_space(0);
    accepted += scripting_addition_move_space_to_display(0, 0, 0, false);
    accepted += scripting_addition_move_space_after_space(0, 0, false);
    accepted += scripting_addition_move_window(1, 10, 20);
    accepted += scripting_addition_set_opacity(1, 0.5f, 0.0f);
    accepted += scripting_addition_set_layer(1, LAYER_ABOVE);
    accepted += scripting_addition_set_sticky(1, true);
    accepted += scripting_addition_set_shadow(1, false);
    accepted += scripting_addition_focus_window(1);
    accepted += scripting_addition_scale_window(1, 0, 0, 100, 100);
    accepted += scripting_addition_swap_window_proxy_in(&animation, 1);
    accepted += scripting_addition_swap_window_proxy_out(&animation, 1);
    accepted += scripting_addition_order_window(1, 1, 2);
    // Zero count also prevents a missing policy guard from querying real windows.
    accepted += scripting_addition_order_window_in(windows, 0);
    accepted += scripting_addition_move_window_list_to_space(0, windows, 2);
    accepted += scripting_addition_move_window_to_space(0, 1);
    return accepted;
}

TEST_FUNC(sip_policy_selection_and_reservations, {
    SIP_TEST_POLICY;
    TEST_CHECK(sip_fallbacks_enabled(), false);
    for (int i = 0; i < SIP_FEATURE_COUNT; ++i) TEST_CHECK(sip_fallbacks_backend(i), SIP_BACKEND_NATIVE);
    sip_fallbacks_commit(true);
    TEST_CHECK(sip_fallbacks_backend(SIP_FEATURE_SPACE_FOCUS), SIP_BACKEND_MISSION_CONTROL);
    TEST_CHECK(sip_fallbacks_backend(SIP_FEATURE_FRAME), SIP_BACKEND_AX);
    TEST_CHECK(sip_fallbacks_backend(SIP_FEATURE_SCRATCH_VISIBILITY), SIP_BACKEND_AX);
    for (int i = SIP_FEATURE_SPACE_LIFECYCLE; i < SIP_FEATURE_COUNT; ++i) TEST_CHECK(sip_fallbacks_backend(i), SIP_BACKEND_UNSUPPORTED);
    TEST_CHECK(sip_fallbacks_backend(SIP_FEATURE_COUNT), SIP_BACKEND_UNSUPPORTED);
    TEST_CHECK(sip_fallbacks_animation_duration(1.0f) == 0.0f, true);
    sip_fallbacks_begin_operation();
    sip_fallbacks_begin_operation();
    TEST_CHECK(sip_fallbacks_busy(), true);
    sip_fallbacks_end_operation();
    TEST_CHECK(sip_fallbacks_busy(), true);
    sip_fallbacks_end_operation();
    sip_fallbacks_end_operation();
    TEST_CHECK(sip_fallbacks_busy(), false);
    sip_fallbacks_commit(false);
    TEST_CHECK(sip_fallbacks_animation_duration(1.0f) == 1.0f, true);
})

TEST_FUNC(sip_policy_all_sa_writes_are_denied, {
    SIP_TEST_POLICY;
    __typeof__(g_sa_payload_transport) saved = g_sa_payload_transport;
    enum sa_error saved_error = g_sa_error;
    g_sa_payload_transport = sip_test_transport;
    sip_test_transports = 0;
    sip_test_transport_result = true;
    sip_fallbacks_commit(true);
    TEST_CHECK(sip_test_all_sa_requests(), 0);
    TEST_CHECK(sip_test_transports, 0);
    TEST_CHECK(strstr(scripting_addition_error_message(), "sip-fallbacks") != NULL, true);
    // Positive control: every builder still reaches only our fake transport off-mode.
    sip_fallbacks_commit(false);
    TEST_CHECK(sip_test_all_sa_requests(), 18);
    TEST_CHECK(sip_test_transports, 18);
    g_sa_payload_transport = saved;
    g_sa_error = saved_error;
})

static int sip_test_frames;
static int sip_test_workers;
static void sip_test_frame(struct window *window, float x, float y, float w, float h)
{
    (void)window; (void)x; (void)y; (void)w; (void)h;
    ++sip_test_frames;
}
static void sip_test_worker(struct window_capture *windows, int count)
{
    (void)windows; (void)count;
    ++sip_test_workers;
}

TEST_FUNC(sip_policy_frame_paths_bypass_proxies, {
    SIP_TEST_POLICY;
    __typeof__(g_window_frame_apply) old_frame = g_window_frame_apply;
    __typeof__(g_window_animation_async) old_worker = g_window_animation_async;
    float duration = g_window_manager.window_animation_duration;
    g_window_frame_apply = sip_test_frame;
    g_window_animation_async = sip_test_worker;
    g_window_manager.window_animation_duration = 1.25f;
    sip_test_frames = sip_test_workers = 0;
    struct window_capture windows[2] = {0};
    sip_fallbacks_commit(true);
    window_manager_animate_window_list(windows, 2);
    window_manager_animate_window(windows[0]);
    window_manager_animate_window_list_async(windows, 2);
    TEST_CHECK(sip_test_frames, 5);
    TEST_CHECK(sip_test_workers, 0);
    TEST_CHECK(g_window_manager.window_animation_duration == 1.25f, true);
    sip_fallbacks_commit(false);
    window_manager_animate_window_list(windows, 2);
    TEST_CHECK(sip_test_workers, 1);
    g_window_manager.window_animation_duration = 0;
    window_manager_animate_window(windows[0]);
    TEST_CHECK(sip_test_frames, 6);
    g_window_frame_apply = old_frame;
    g_window_animation_async = old_worker;
    g_window_manager.window_animation_duration = duration;
})

static uint64_t sip_test_space(uint32_t wid) { return wid == 1 ? 7 : 8; }

TEST_FUNC(sip_policy_rejects_before_layout_or_metadata_changes, {
    SIP_TEST_POLICY;
    __typeof__(g_sa_payload_transport) saved_transport = g_sa_payload_transport;
    __typeof__(g_window_transfer_space) saved_space = g_window_transfer_space;
    enum sa_error saved_error = g_sa_error;
    g_sa_payload_transport = sip_test_transport;
    g_window_transfer_space = sip_test_space;
    sip_test_transports = 0;
    sip_test_transport_result = false;
    sip_fallbacks_commit(true);
    struct window_manager wm = {0};
    struct window a = {0};
    struct window b = {0};
    a.id = 1;
    b.id = 2;
    a.layer = LAYER_NORMAL;
    a.opacity = 0.75f;
    wm.active_window_opacity = 0.8f;
    wm.normal_window_opacity = 0.9f;
    wm.purify_mode = PURIFY_DISABLED;
    TEST_CHECK(window_manager_set_window_layer(&a, LAYER_ABOVE), false);
    TEST_CHECK(a.layer, LAYER_NORMAL);
    TEST_CHECK(window_manager_set_opacity(&wm, &a, 0.25f), false);
    TEST_CHECK(a.opacity == 0.75f, true);
    window_manager_set_window_opacity_enabled(&wm, true);
    window_manager_set_active_window_opacity(&wm, 0.1f);
    window_manager_set_normal_window_opacity(&wm, 0.2f);
    window_manager_set_purify_mode(&wm, PURIFY_ALWAYS);
    window_manager_adjust_layer(&a, LAYER_BELOW);
    window_manager_purify_window(&wm, &a);
    window_manager_make_window_sticky(NULL, &wm, &a, true);
    window_manager_toggle_window_shadow(&a);
    window_manager_toggle_window_pip(NULL, &a);
    TEST_CHECK(wm.enable_window_opacity, false);
    TEST_CHECK(wm.active_window_opacity == 0.8f, true);
    TEST_CHECK(wm.normal_window_opacity == 0.9f, true);
    TEST_CHECK(wm.purify_mode, PURIFY_DISABLED);
    TEST_CHECK(window_check_flag(&a, WINDOW_STICKY), false);
    TEST_CHECK(window_manager_send_window_to_space(NULL, &wm, &a, 8, false), false);
    TEST_CHECK(window_manager_stack_window(NULL, &wm, &a, &b), WINDOW_OP_ERROR_SIP_UNSUPPORTED);
    TEST_CHECK(window_manager_warp_window(NULL, &wm, &a, &b), WINDOW_OP_ERROR_SIP_UNSUPPORTED);
    TEST_CHECK(window_manager_swap_window(NULL, &wm, &a, &b), WINDOW_OP_ERROR_SIP_UNSUPPORTED);
    TEST_CHECK(wm.managed_window.count, 0);
    TEST_CHECK(sip_test_transports, 0);
    // Failed native transport must not optimistically overwrite layer metadata.
    sip_fallbacks_commit(false);
    TEST_CHECK(window_manager_set_window_layer(&a, LAYER_ABOVE), false);
    TEST_CHECK(a.layer, LAYER_NORMAL);
    TEST_CHECK(sip_test_transports, 1);
    g_sa_payload_transport = saved_transport;
    g_window_transfer_space = saved_space;
    g_sa_error = saved_error;
})

TEST_FUNC(sip_policy_config_and_legacy_selector_gating, {
    __typeof__(g_scratchpad_io) old_io = g_scratchpad_io;
    enum scratchpad_visibility_backend old_mode = g_scratchpad_visibility_mode;
    struct window_manager old_wm = g_window_manager;
    scratch_io_setup();
    sip_fallbacks_commit(false);
    g_window_manager = (struct window_manager){0};
    FILE *rsp = tmpfile();
    TEST_CHECK(rsp != NULL, true);
    if (rsp) {
        struct token domain = {0};
        domain.text = "config";
        domain.length = 6;
        char get[] = "sip-fallbacks\0";
        char invalid[] = "sip-fallbacks\0invalid\0";
        char enable[] = "sip-fallbacks\0on\0";
        char opacity[] = "window_opacity\0on\0";
        char shadow[] = "window_shadow\0off\0";
        char clean[] = "space_cleaner\0on\0";
        char duration[] = "window_animation_duration\0" "1.75\0";
        char legacy[] = "scratchpad_visibility\0scripting-addition\0";
        handle_domain_config(rsp, domain, get);
        handle_domain_config(rsp, domain, invalid);
        TEST_CHECK(sip_fallbacks_enabled(), false);
        handle_domain_config(rsp, domain, enable);
        handle_domain_config(rsp, domain, get);
        handle_domain_config(rsp, domain, legacy);
        handle_domain_config(rsp, domain, opacity);
        handle_domain_config(rsp, domain, shadow);
        handle_domain_config(rsp, domain, clean);
        handle_domain_config(rsp, domain, duration);
        TEST_CHECK(g_window_manager.enable_window_opacity, false);
        TEST_CHECK(g_window_manager.window_animation_duration == 1.75f, true);
        TEST_CHECK(window_manager_scratchpad_visibility(), SCRATCHPAD_VISIBILITY_AX);
        fflush(rsp);
        rewind(rsp);
        char output[2048] = {0};
        fread(output, 1, sizeof(output) - 1, rsp);
        TEST_CHECK(strstr(output, "off\n") != NULL, true);
        TEST_CHECK(strstr(output, "on\n") != NULL, true);
        TEST_CHECK(strstr(output, "expects auto, on or off") != NULL, true);
        TEST_CHECK(strstr(output, "cannot override sip-fallbacks") != NULL, true);
        TEST_CHECK(strstr(output, "no equivalent verified") != NULL, true);
        fclose(rsp);
    }
    g_window_manager = old_wm;
    g_scratchpad_visibility_mode = old_mode;
    g_scratchpad_io = old_io;
})

TEST_FUNC(sip_policy_auto_overrides_use_startup_snapshot, {
    SIP_TEST_POLICY;
    bool old_auto = sip_fallbacks_auto_enabled();
    struct window_manager old_wm = g_window_manager;
    g_window_manager = (struct window_manager){0};
    struct token domain = {0};
    domain.text = "config";
    domain.length = 6;
    char force_on[] = "sip-fallbacks\0on\0";
    char force_off[] = "sip-fallbacks\0off\0";
    char automatic[] = "sip-fallbacks\0auto\0";
    FILE *rsp = tmpfile();
    TEST_CHECK(rsp != NULL, true);
    if (rsp) {
        sip_fallbacks_initialize(false);
        handle_domain_config(rsp, domain, force_off);
        TEST_CHECK(sip_fallbacks_enabled(), false);
        sip_fallbacks_begin_operation();
        handle_domain_config(rsp, domain, automatic);
        TEST_CHECK(sip_fallbacks_enabled(), false);
        sip_fallbacks_end_operation();
        handle_domain_config(rsp, domain, automatic);
        TEST_CHECK(sip_fallbacks_enabled(), true);
        sip_fallbacks_initialize(true);
        handle_domain_config(rsp, domain, force_on);
        TEST_CHECK(sip_fallbacks_enabled(), true);
        handle_domain_config(rsp, domain, automatic);
        TEST_CHECK(sip_fallbacks_enabled(), false);
        fclose(rsp);
    }
    g_window_manager = old_wm;
    sip_fallbacks_initialize(!old_auto);
})

TEST_FUNC(sip_policy_mode_changes_require_restored_idle_stacks, {
    __typeof__(g_scratchpad_io) old_io = g_scratchpad_io;
    enum scratchpad_visibility_backend old_mode = g_scratchpad_visibility_mode;
    scratch_io_setup();
    struct window_manager wm = {0};
    struct scratchpad scratchpad = {0};
    struct window window = {0};
    window.id = 1;
    scratchpad.label = "fixture";
    scratchpad.visibility_backend = SCRATCHPAD_VISIBILITY_AX;
    scratch_stack_test_add_member(&scratchpad, &window);
    buf_push(wm.scratchpads, scratchpad);
    scratch_io_fake.hidden[0] = true;
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), false);
    TEST_CHECK(sip_fallbacks_enabled(), true);
    TEST_CHECK(wm.scratchpads[0].visibility_backend, SCRATCHPAD_VISIBILITY_AX);
    scratch_io_fake.hidden[0] = false;
    wm.scratchpads[0].transition = SCRATCHPAD_TRANSITION_SHOWING;
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), false);
    wm.scratchpads[0].transition = SCRATCHPAD_TRANSITION_IDLE;
    sip_fallbacks_begin_operation();
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), false);
    sip_fallbacks_end_operation();
    wm.window_animations_table.count = 1;
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), false);
    wm.window_animations_table.count = 0;
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), true);
    TEST_CHECK(wm.scratchpads[0].visibility_backend, SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(window_manager_scratchpad_visibility(), SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(window_manager_set_scratchpad_visibility(&wm, SCRATCHPAD_VISIBILITY_AX), false);
    TEST_CHECK(window_manager_set_scratchpad_visibility(&wm, SCRATCHPAD_VISIBILITY_AUTO), true);
    TEST_CHECK(window_manager_scratchpad_visibility(), SCRATCHPAD_VISIBILITY_SA);
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, true), true);
    TEST_CHECK(wm.scratchpads[0].visibility_backend, SCRATCHPAD_VISIBILITY_AX);
    TEST_CHECK(scratch_io_fake.writes, 0);
    TEST_CHECK(scratch_io_moves, 0);
    TEST_CHECK(scratch_io_focuses, 0);
    buf_free(wm.scratchpads);
    buf_free(scratchpad.members);
    g_scratchpad_visibility_mode = old_mode;
    g_scratchpad_io = old_io;
})
