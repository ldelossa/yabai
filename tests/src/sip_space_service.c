static int sip_service_schedules;
static int sip_service_deliveries;
static bool sip_service_success;
static void sip_service_schedule(uint64_t generation) { (void)generation; ++sip_service_schedules; }
static void sip_service_deliver(const char *message, bool success, uint64_t generation)
{
    (void)message; (void)generation;
    ++sip_service_deliveries;
    sip_service_success = success;
}

struct sip_service_fixture {
    struct sip_focus_fake fake;
    struct sip_focus_controller controller;
    struct sip_focus_ops io;
    void (*schedule)(uint64_t);
    void (*deliver)(const char *, bool, uint64_t);
    uint64_t native_generation;
    bool tick, mode;
};
static void sip_service_setup(struct sip_service_fixture *fixture)
{
    assert(!g_sip_focus_controller.active && !g_sip_deferred_response && !sip_fallbacks_busy());
    fixture->controller = g_sip_focus_controller;
    fixture->io = g_sip_focus_io;
    fixture->schedule = g_sip_focus_schedule;
    fixture->deliver = g_sip_focus_deliver;
    fixture->native_generation = atomic_load(&g_space_workflow_focus_generation);
    fixture->tick = g_sip_focus_tick_pending;
    fixture->mode = sip_fallbacks_enabled();
    fixture->fake = sip_focus_fake_new();
    g_sip_focus_controller = (struct sip_focus_controller){0};
    g_sip_focus_io = sip_focus_fake_ops(&fixture->fake);
    g_sip_focus_schedule = sip_service_schedule;
    g_sip_focus_deliver = sip_service_deliver;
    g_sip_focus_tick_pending = false;
    sip_fallbacks_commit(true);
    sip_service_schedules = sip_service_deliveries = 0;
    sip_service_success = false;
}
static void sip_service_cleanup(struct sip_service_fixture *fixture)
{
    if (g_sip_focus_controller.active) {
        ++fixture->fake.world.input;
        sip_space_focus_notify();
    }
    assert(!g_sip_focus_controller.active && !g_sip_deferred_response && !sip_fallbacks_busy());
    g_sip_focus_controller = fixture->controller;
    g_sip_focus_io = fixture->io;
    g_sip_focus_schedule = fixture->schedule;
    g_sip_focus_deliver = fixture->deliver;
    g_sip_focus_tick_pending = fixture->tick;
    atomic_store(&g_space_workflow_focus_generation, fixture->native_generation);
    sip_fallbacks_commit(fixture->mode);
}
static bool sip_service_native_request(uint64_t sid)
{
    struct space_workflow_request *request = calloc(1, sizeof(*request));
    if (!request) return false;
    request->type = SPACE_WORKFLOW_FOCUS;
    request->sid = sid;
    space_workflow_handle_request(request);
    return true;
}
static void sip_service_arrive(struct sip_service_fixture *fixture)
{
    fixture->fake.world.displays[0].visible = 20;
    fixture->fake.world.mission_control = false;
    sip_space_focus_notify();
}

TEST_FUNC(sip_service_preflight_query_never_opens_mission_control, {
    struct sip_service_fixture fixture = {0};
    sip_service_setup(&fixture);
    FILE *rsp = tmpfile();
    TEST_CHECK(rsp != NULL, true);
    if (rsp) {
        struct token domain = {0};
        char command[] = "--sip-preflight\0";
        handle_domain_query(rsp, domain, command);
        fixture.fake.capture_ok = false;
        strcpy(fixture.fake.world.diagnostic, "WindowManager AX root children (-25204).");
        handle_domain_query(rsp, domain, command);
        int reads = fixture.fake.reads;
        sip_fallbacks_begin_operation();
        handle_domain_query(rsp, domain, command);
        sip_fallbacks_end_operation();
        TEST_CHECK(fixture.fake.reads, reads);
        rewind(rsp);
        char output[512] = {0};
        fread(output, 1, sizeof(output) - 1, rsp);
        TEST_CHECK(strstr(output, "Preflight OK") != NULL, true);
        TEST_CHECK(strstr(output, fixture.fake.world.diagnostic) != NULL, true);
        TEST_CHECK(strstr(output, "operation is pending") != NULL, true);
        fclose(rsp);
    }
    TEST_CHECK(fixture.fake.opens + fixture.fake.presses + fixture.fake.cancels + sip_service_schedules, 0);
    TEST_CHECK(sip_fallbacks_busy(), false);
    sip_service_cleanup(&fixture);
})

TEST_FUNC(sip_service_reserves_mode_and_coalesces_notifications, {
    struct sip_service_fixture fixture = {0};
    sip_service_setup(&fixture);
    uint64_t current = g_space_manager.current_space_id;
    uint64_t recent = g_space_manager.last_space_id;
    TEST_CHECK(sip_space_focus_request(20, sip_focus_fake_done, &fixture.fake), SIP_FOCUS_PENDING);
    TEST_CHECK(sip_fallbacks_busy(), true);
    TEST_CHECK(sip_service_schedules, 1);
    uint64_t generation = g_sip_focus_controller.generation;
    sip_space_focus_notify();
    sip_space_focus_notify();
    TEST_CHECK(fixture.fake.presses, 1);
    TEST_CHECK(sip_service_schedules, 1);
    TEST_CHECK(fixture.fake.completions, 0);
    struct window_manager wm = {0};
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), false);
    TEST_CHECK(sip_space_focus_request(40, sip_focus_fake_done, &fixture.fake), SIP_FOCUS_FAILED);
    sip_space_focus_tick(generation - 1, true);
    TEST_CHECK(g_sip_focus_tick_pending, true);
    sip_service_arrive(&fixture);
    TEST_CHECK(fixture.fake.completions, 1);
    TEST_CHECK(fixture.fake.success, true);
    TEST_CHECK(sip_fallbacks_busy(), false);
    TEST_CHECK(g_sip_focus_tick_pending, false);
    TEST_CHECK(g_space_manager.current_space_id == current, true);
    TEST_CHECK(g_space_manager.last_space_id == recent, true);
    sip_space_focus_tick(generation, true);
    TEST_CHECK(fixture.fake.completions, 1);
    sip_service_cleanup(&fixture);
})

TEST_FUNC(sip_service_native_completion_respects_ui_owner, {
    struct sip_service_fixture fixture = {0};
    sip_service_setup(&fixture);
    TEST_CHECK(sip_service_native_request(20), true);
    TEST_CHECK(sip_service_deliveries, 0);
    sip_space_focus_notify();
    sip_service_arrive(&fixture);
    TEST_CHECK(sip_service_deliveries, 1);
    TEST_CHECK(sip_service_success, true);
    fixture.fake = sip_focus_fake_new();
    TEST_CHECK(sip_service_native_request(20), true);
    sip_space_focus_notify();
    space_workflow_invalidate_focus_result(); // Escape/new picker must not resurrect.
    sip_service_arrive(&fixture);
    TEST_CHECK(sip_service_deliveries, 1);
    TEST_CHECK(sip_fallbacks_busy(), false);
    TEST_CHECK(sip_service_native_request(20), true); // Fresh already-active completion.
    TEST_CHECK(sip_service_deliveries, 2);
    TEST_CHECK(sip_service_success, true);
    sip_service_cleanup(&fixture);
})

static bool sip_service_socket(int *fds, FILE **rsp)
{
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds)) return false;
    int no_sigpipe = 1;
    setsockopt(fds[0], SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe));
    int flags = fcntl(fds[1], F_GETFL);
    fcntl(fds[1], F_SETFL, flags | O_NONBLOCK);
    *rsp = fdopen(fds[0], "w");
    if (*rsp) return true;
    close(fds[0]);
    close(fds[1]);
    return false;
}

TEST_FUNC(sip_service_cli_socket_stays_open_until_observed_result, {
    struct sip_service_fixture fixture = {0};
    sip_service_setup(&fixture);
    int fds[2];
    FILE *rsp = NULL;
    bool opened = sip_service_socket(fds, &rsp);
    TEST_CHECK(opened, true);
    if (opened) {
        char empty[] = "\0";
        message_sip_focus(rsp, 20, 0, empty);
        TEST_CHECK(message_response_is_deferred(rsp), true);
        char output[512] = {0};
        TEST_CHECK((int)read(fds[1], output, sizeof(output) - 1), -1);
        TEST_CHECK(errno == EAGAIN || errno == EWOULDBLOCK, true);
        sip_space_focus_notify();
        TEST_CHECK(message_response_is_deferred(rsp), true);
        sip_service_arrive(&fixture);
        TEST_CHECK(g_sip_deferred_response == NULL, true);
        TEST_CHECK((int)read(fds[1], output, sizeof(output) - 1), 0);
        close(fds[1]);
    }
    fixture.fake = sip_focus_fake_new();
    opened = sip_service_socket(fds, &rsp);
    TEST_CHECK(opened, true);
    if (opened) {
        char empty[] = "\0";
        message_sip_focus(rsp, 20, 0, empty);
        ++fixture.fake.world.input;
        sip_space_focus_notify();
        char output[512] = {0};
        int count = (int)read(fds[1], output, sizeof(output) - 1);
        TEST_CHECK(count > 0, true);
        TEST_CHECK(strstr(output, "cancelled") != NULL, true);
        TEST_CHECK(g_sip_deferred_response == NULL, true);
        TEST_CHECK((int)read(fds[1], output, sizeof(output) - 1), 0);
        close(fds[1]);
    }
    sip_service_cleanup(&fixture);
})

TEST_FUNC(sip_service_rejects_ambiguous_display_and_chained_focus, {
    struct sip_service_fixture fixture = {0};
    sip_service_setup(&fixture);
    TEST_CHECK(sip_space_focus_request_for_display(20, 2, sip_focus_fake_done, &fixture.fake), SIP_FOCUS_FAILED);
    TEST_CHECK(fixture.fake.opens + fixture.fake.presses, 0);
    TEST_CHECK(sip_fallbacks_busy(), false);
    FILE *rsp = tmpfile();
    TEST_CHECK(rsp != NULL, true);
    if (rsp) {
        char trailing[] = "--layout\0bsp\0";
        message_sip_focus(rsp, 20, 0, trailing);
        TEST_CHECK(message_response_is_deferred(rsp), false);
        TEST_CHECK(fixture.fake.opens, 0);
        fflush(rsp);
        rewind(rsp);
        char output[512] = {0};
        fread(output, 1, sizeof(output) - 1, rsp);
        TEST_CHECK(strstr(output, "chained operations") != NULL, true);
        fclose(rsp);
    }
    // A disconnected client must still release the reservation and response.
    int fds[2];
    bool opened = sip_service_socket(fds, &rsp);
    TEST_CHECK(opened, true);
    if (opened) {
        char empty[] = "\0";
        message_sip_focus(rsp, 20, 0, empty);
        close(fds[1]);
        ++fixture.fake.world.input;
        sip_space_focus_notify();
        TEST_CHECK(g_sip_deferred_response == NULL, true);
        TEST_CHECK(sip_fallbacks_busy(), false);
    }
    sip_service_cleanup(&fixture);
})
