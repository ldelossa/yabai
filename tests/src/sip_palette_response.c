static struct command_palette_execution_request *sip_captured_request(void)
{
    struct command_palette_execution_request *request = calloc(1, sizeof(*request));
    if (!request) return NULL;
    request->action = command_palette_find_action("space.focus");
    request->argument = strdup("20");
    request->completion_generation = space_workflow_focus_result_generation();
    if (!request->argument) { free(request); return NULL; }
    return request;
}

TEST_FUNC(sip_captured_palette_preserves_response_and_request_until_done, {
    struct sip_service_fixture fixture = {0};
    sip_service_setup(&fixture);
    __typeof__(g_sip_ipc_deliver) old_deliver = g_sip_ipc_deliver;
    g_sip_ipc_deliver = sip_service_deliver;
    FILE *rsp = tmpfile();
    struct command_palette_execution_request *request = sip_captured_request();
    TEST_CHECK(rsp != NULL && request != NULL, true);
    if (rsp && request) {
        int fd = fileno(rsp);
        char empty[2] = {0};
        message_sip_focus(rsp, 20, 0, empty);
        TEST_CHECK(command_palette_defer_action_result(rsp, request), true);
        TEST_CHECK(command_palette_defer_action_result(rsp, request), true); // Same owner attachment is idempotent.
        TEST_CHECK(fcntl(fd, F_GETFD) >= 0, true);
        TEST_CHECK(sip_service_deliveries, 0);
        sip_space_focus_notify();
        TEST_CHECK(fcntl(fd, F_GETFD) >= 0, true);
        TEST_CHECK(sip_service_deliveries, 0);
        sip_service_arrive(&fixture);
        TEST_CHECK(sip_service_deliveries, 1);
        TEST_CHECK(sip_service_success, true);
        TEST_CHECK(fcntl(fd, F_GETFD), -1);
        TEST_CHECK(errno, EBADF);
        TEST_CHECK(g_sip_deferred_response == NULL, true);
        TEST_CHECK(g_sip_response_completion == NULL, true);
        TEST_CHECK(g_sip_response_context == NULL, true);
    } else {
        if (rsp) fclose(rsp);
        if (request) { free(request->argument); free(request); }
    }
    sip_service_cleanup(&fixture);
    g_sip_ipc_deliver = old_deliver;
})

TEST_FUNC(sip_captured_palette_failure_and_stale_ui_cleanup, {
    struct sip_service_fixture fixture = {0};
    sip_service_setup(&fixture);
    __typeof__(g_sip_ipc_deliver) old_deliver = g_sip_ipc_deliver;
    g_sip_ipc_deliver = sip_service_deliver;
    FILE *rsp = tmpfile();
    struct command_palette_execution_request *request = sip_captured_request();
    TEST_CHECK(rsp != NULL && request != NULL, true);
    if (rsp && request) {
        char empty[2] = {0};
        message_sip_focus(rsp, 20, 0, empty);
        TEST_CHECK(command_palette_defer_action_result(rsp, request), true);
        ++fixture.fake.world.input;
        sip_space_focus_notify();
        TEST_CHECK(sip_service_deliveries, 1);
        TEST_CHECK(sip_service_success, false);
        TEST_CHECK(g_sip_deferred_response == NULL, true);
    } else {
        if (rsp) fclose(rsp);
        if (request) { free(request->argument); free(request); }
    }
    fixture.fake = sip_focus_fake_new();
    rsp = tmpfile();
    request = sip_captured_request();
    TEST_CHECK(rsp != NULL && request != NULL, true);
    if (rsp && request) {
        char empty[2] = {0};
        message_sip_focus(rsp, 20, 0, empty);
        TEST_CHECK(command_palette_defer_action_result(rsp, request), true);
        sip_space_focus_notify();
        space_workflow_invalidate_focus_result();
        sip_service_arrive(&fixture);
        TEST_CHECK(sip_service_deliveries, 1);
        TEST_CHECK(g_sip_deferred_response == NULL, true);
        TEST_CHECK(g_sip_response_completion == NULL, true);
    } else {
        if (rsp) fclose(rsp);
        if (request) { free(request->argument); free(request); }
    }
    rsp = tmpfile();
    request = sip_captured_request();
    TEST_CHECK(rsp != NULL && request != NULL, true);
    if (rsp && request) TEST_CHECK(command_palette_defer_action_result(rsp, request), false);
    if (rsp) fclose(rsp);
    if (request) { free(request->argument); free(request); }
    sip_service_cleanup(&fixture);
    g_sip_ipc_deliver = old_deliver;
})
