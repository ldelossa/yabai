struct sip_scratch_service_fixture {
    struct sip_scratch_fake fake;
    struct sip_scratch_controller controller;
    __typeof__(g_sip_scratch_prepare) prepare;
    __typeof__(g_sip_scratch_schedule) schedule;
    __typeof__(g_sip_ipc_deliver) deliver;
    bool mode, tick;
    uint64_t generation;
};
static struct sip_scratch_fake *sip_scratch_service_fake;
static bool sip_scratch_service_prepare(const char *label, struct sip_scratch_ops *ops, size_t *count, char *error, size_t capacity)
{
    if (strcmp(label, "fixture")) { snprintf(error, capacity, "Unknown scratch stack."); return false; }
    *ops = sip_scratch_fake_ops(sip_scratch_service_fake);
    ops->reapply = true;
    *count = 2;
    return true;
}
static void sip_scratch_service_setup(struct sip_scratch_service_fixture *fixture)
{
    assert(!sip_fallbacks_busy() && !g_sip_scratch_controller.active && !g_sip_deferred_response);
    fixture->controller = g_sip_scratch_controller;
    fixture->prepare = g_sip_scratch_prepare;
    fixture->schedule = g_sip_scratch_schedule;
    fixture->deliver = g_sip_ipc_deliver;
    fixture->mode = sip_fallbacks_enabled();
    fixture->tick = g_sip_scratch_tick_pending;
    fixture->generation = space_workflow_focus_result_generation();
    fixture->fake = sip_scratch_fake_new();
    sip_scratch_service_fake = &fixture->fake;
    g_sip_scratch_prepare = sip_scratch_service_prepare;
    g_sip_scratch_schedule = sip_service_schedule;
    g_sip_ipc_deliver = sip_service_deliver;
    g_sip_scratch_controller = (struct sip_scratch_controller){0};
    g_sip_scratch_tick_pending = false;
    sip_fallbacks_commit(true);
    sip_service_schedules = sip_service_deliveries = 0;
}
static void sip_scratch_service_cleanup(struct sip_scratch_service_fixture *fixture)
{
    if (g_sip_scratch_controller.active) {
        ++fixture->fake.world.input;
        sip_scratch_notify();
        fixture->fake.now = g_sip_scratch_controller.deadline;
        sip_scratch_notify();
    }
    assert(!g_sip_scratch_controller.active && !sip_fallbacks_busy() && !g_sip_deferred_response);
    g_sip_scratch_controller = fixture->controller;
    g_sip_scratch_prepare = fixture->prepare;
    g_sip_scratch_schedule = fixture->schedule;
    g_sip_ipc_deliver = fixture->deliver;
    g_sip_scratch_tick_pending = fixture->tick;
    atomic_store(&g_space_workflow_focus_generation, fixture->generation);
    sip_fallbacks_commit(fixture->mode);
    sip_scratch_service_fake = NULL;
}
static void sip_scratch_service_arrive(struct sip_scratch_service_fixture *fixture)
{
    fixture->fake.members[0].space = fixture->fake.members[1].space = 3;
    sip_scratch_notify();
    fixture->fake.members[0].hidden = fixture->fake.members[1].hidden = false;
    sip_scratch_notify();
}

TEST_FUNC(sip_scratch_service_serializes_and_ignores_stale_timers, {
    struct sip_scratch_service_fixture fixture = {0};
    sip_scratch_service_setup(&fixture);
    TEST_CHECK(sip_scratch_request("fixture", SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fixture.fake), SIP_SCRATCH_PENDING);
    TEST_CHECK(sip_fallbacks_busy(), true);
    TEST_CHECK(sip_service_schedules, 1);
    uint64_t generation = g_sip_scratch_controller.generation;
    sip_scratch_notify();
    sip_scratch_notify();
    TEST_CHECK(sip_service_schedules, 1);
    TEST_CHECK(fixture.fake.commits + fixture.fake.writes, 0);
    struct window_manager wm = {0};
    TEST_CHECK(window_manager_set_sip_fallbacks(&wm, false), false);
    TEST_CHECK(sip_scratch_request("fixture", SIP_SCRATCH_HIDE, NULL, NULL), SIP_SCRATCH_FAILED);
    TEST_CHECK(sip_space_focus_request(20, NULL, NULL), SIP_FOCUS_FAILED);
    sip_scratch_tick(generation - 1, true);
    TEST_CHECK(g_sip_scratch_tick_pending, true);
    sip_scratch_service_arrive(&fixture);
    TEST_CHECK(fixture.fake.completions, 1);
    TEST_CHECK(fixture.fake.success, true);
    TEST_CHECK(sip_fallbacks_busy(), false);
    TEST_CHECK(g_sip_scratch_tick_pending, false);
    sip_scratch_tick(generation, true);
    TEST_CHECK(fixture.fake.completions, 1);
    TEST_CHECK(sip_scratch_request("missing", SIP_SCRATCH_SHOW, NULL, NULL), SIP_SCRATCH_FAILED);
    TEST_CHECK(strstr(sip_scratch_error(), "Unknown") != NULL, true);
    sip_scratch_service_cleanup(&fixture);
})

TEST_FUNC(sip_scratch_socket_and_captured_owners_wait_for_observation, {
    struct sip_scratch_service_fixture fixture = {0};
    sip_scratch_service_setup(&fixture);
    int fds[2];
    FILE *rsp = NULL;
    TEST_CHECK(sip_service_socket(fds, &rsp), true);
    if (rsp) {
        message_sip_scratch(rsp, "fixture", SIP_SCRATCH_SHOW, NULL);
        TEST_CHECK(message_response_is_deferred(rsp), true);
        char buffer[512];
        TEST_CHECK((int)read(fds[1], buffer, sizeof(buffer)), -1);
        TEST_CHECK(errno == EAGAIN || errno == EWOULDBLOCK, true);
        sip_scratch_notify();
        TEST_CHECK((int)read(fds[1], buffer, sizeof(buffer)), -1);
        sip_scratch_service_arrive(&fixture);
        TEST_CHECK((int)read(fds[1], buffer, sizeof(buffer)), 0);
        TEST_CHECK(g_sip_deferred_response == NULL, true);
        close(fds[1]);
    }
    fixture.fake = sip_scratch_fake_new();
    rsp = tmpfile();
    struct command_palette_execution_request *request = sip_captured_request();
    TEST_CHECK(rsp != NULL && request != NULL, true);
    if (rsp && request) {
        int fd = fileno(rsp);
        message_sip_scratch(rsp, "fixture", SIP_SCRATCH_SHOW, NULL);
        TEST_CHECK(command_palette_defer_action_result(rsp, request), true);
        TEST_CHECK(fcntl(fd, F_GETFD) >= 0, true);
        TEST_CHECK(sip_service_deliveries, 0);
        sip_scratch_service_arrive(&fixture);
        TEST_CHECK(sip_service_deliveries, 1);
        TEST_CHECK(sip_service_success, true);
        TEST_CHECK(fcntl(fd, F_GETFD), -1);
        TEST_CHECK(g_sip_response_completion == NULL, true);
        TEST_CHECK(g_sip_response_context == NULL, true);
    } else {
        if (rsp) fclose(rsp);
        if (request) { free(request->argument); free(request); }
    }
    sip_scratch_service_cleanup(&fixture);
})

TEST_FUNC(sip_scratch_native_ui_generation_and_disconnected_failure, {
    struct sip_scratch_service_fixture fixture = {0};
    sip_scratch_service_setup(&fixture);
    command_palette_execute_scratchpad_show(NULL, true, "fixture");
    TEST_CHECK(sip_service_deliveries, 0);
    space_workflow_invalidate_focus_result();
    sip_scratch_service_arrive(&fixture);
    TEST_CHECK(sip_service_deliveries, 0);
    fixture.fake = sip_scratch_fake_new();
    command_palette_execute_scratchpad_show(NULL, true, "fixture");
    ++fixture.fake.world.input;
    sip_scratch_notify();
    TEST_CHECK(sip_service_deliveries, 1);
    TEST_CHECK(sip_service_success, false);
    fixture.fake = sip_scratch_fake_new();
    int fds[2];
    FILE *rsp = NULL;
    TEST_CHECK(sip_service_socket(fds, &rsp), true);
    if (rsp) {
        message_sip_scratch(rsp, "fixture", SIP_SCRATCH_SHOW, NULL);
        close(fds[1]);
        fixture.fake.now = g_sip_scratch_controller.deadline;
        sip_scratch_notify();
        TEST_CHECK(g_sip_deferred_response == NULL, true);
        TEST_CHECK(sip_fallbacks_busy(), false);
    }
    rsp = tmpfile();
    if (rsp) {
        char chained[] = "--focus\0first\0";
        message_sip_scratch(rsp, "fixture", SIP_SCRATCH_SHOW, chained);
        TEST_CHECK(message_response_is_deferred(rsp), false);
        TEST_CHECK(sip_scratch_busy(), false);
        fclose(rsp);
    }
    sip_scratch_service_cleanup(&fixture);
})
