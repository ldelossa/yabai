struct sip_focus_fake {
    struct sip_focus_world world;
    uint64_t now;
    bool capture_ok, open_ok, ready, press_ok, alive, cancel_ok;
    int reads, change_on_read, opens, presses, cancels, releases, completions;
    bool success;
    char message[256];
};

static struct sip_focus_world sip_test_world(void)
{
    struct sip_focus_world world = {0};
    world.display_count = 2;
    world.space_count = 4;
    world.active_display = 1;
    world.provider_count = 2;
    world.providers[0] = 100;
    world.providers[1] = 200;
    world.trusted = true;
    for (size_t i = 0; i < 2; ++i) {
        world.displays[i].id = (uint32_t)i + 1;
        snprintf(world.displays[i].uuid, SIP_FOCUS_UUID_SIZE, "display-%zu", i);
        world.displays[i].bounds = (struct sip_focus_rect){(double)i * 1200, 0, 1200, 800};
    }
    const uint64_t ids[] = {3, 20, 40, 41};
    for (size_t i = 0; i < 4; ++i) {
        world.spaces[i].id = ids[i];
        world.spaces[i].display = i < 2 ? 1 : 2;
        world.spaces[i].user = true;
        snprintf(world.spaces[i].uuid, SIP_FOCUS_UUID_SIZE, "space-%zu", i);
    }
    world.displays[0].visible = 3;
    world.displays[1].visible = 40;
    return world;
}

static struct sip_focus_fake sip_focus_fake_new(void)
{
    struct sip_focus_fake fake = {0};
    fake.world = sip_test_world();
    fake.capture_ok = fake.open_ok = fake.ready = fake.press_ok = fake.alive = fake.cancel_ok = true;
    return fake;
}

static uint64_t sip_focus_fake_now(void *context) { return ((struct sip_focus_fake *)context)->now; }
static bool sip_focus_fake_capture(void *context, struct sip_focus_world *world)
{
    struct sip_focus_fake *fake = context;
    if (++fake->reads == fake->change_on_read) ++fake->world.input;
    *world = fake->world;
    return fake->capture_ok;
}
static bool sip_focus_fake_open(void *context)
{
    struct sip_focus_fake *fake = context;
    ++fake->opens;
    if (fake->open_ok) fake->world.mission_control = true;
    return fake->open_ok;
}
static enum sip_mc_probe sip_focus_fake_locate(void *context, const struct sip_focus_world *world, uint64_t sid, struct sip_focus_target *target)
{
    (void)world; (void)sid;
    struct sip_focus_fake *fake = context;
    if (!fake->ready) return SIP_MC_WAIT;
    target->opaque = fake;
    target->provider = 100;
    return SIP_MC_READY;
}
static bool sip_focus_fake_press(void *context, struct sip_focus_target *target)
{
    (void)target;
    struct sip_focus_fake *fake = context;
    ++fake->presses;
    return fake->press_ok;
}
static bool sip_focus_fake_alive(void *context, const struct sip_focus_target *target)
{
    (void)target;
    return ((struct sip_focus_fake *)context)->alive;
}
static bool sip_focus_fake_cancel(void *context, const struct sip_focus_target *target)
{
    (void)target;
    struct sip_focus_fake *fake = context;
    ++fake->cancels;
    return fake->cancel_ok;
}
static void sip_focus_fake_release(void *context, struct sip_focus_target *target)
{
    if (target->opaque) ++((struct sip_focus_fake *)context)->releases;
    target->opaque = NULL;
}
static void sip_focus_fake_done(void *context, bool success, const char *message)
{
    struct sip_focus_fake *fake = context;
    ++fake->completions;
    fake->success = success;
    snprintf(fake->message, sizeof(fake->message), "%s", message);
}
static struct sip_focus_ops sip_focus_fake_ops(struct sip_focus_fake *fake)
{
    return (struct sip_focus_ops) {
        .context = fake, .now = sip_focus_fake_now, .capture = sip_focus_fake_capture,
        .open = sip_focus_fake_open, .locate = sip_focus_fake_locate,
        .press = sip_focus_fake_press, .alive = sip_focus_fake_alive,
        .cancel = sip_focus_fake_cancel, .release = sip_focus_fake_release,
    };
}

static int sip_mc_test_add(struct sip_mc_tree *tree, int parent, enum sip_mc_role role, const char *identifier)
{
    int index = (int)tree->count++;
    tree->nodes[index].parent = parent;
    tree->nodes[index].role = role;
    tree->nodes[index].press = role == SIP_MC_BUTTON;
    snprintf(tree->nodes[index].identifier, sizeof(tree->nodes[index].identifier), "%s", identifier);
    return index;
}
static void sip_mc_test_tree(struct sip_mc_tree *tree, bool dock)
{
    memset(tree, 0, sizeof(*tree));
    tree->pid = 100;
    int root = sip_mc_test_add(tree, -1, SIP_MC_OTHER, "");
    if (dock) root = sip_mc_test_add(tree, root, SIP_MC_GROUP, "mc");
    int display = sip_mc_test_add(tree, root, SIP_MC_GROUP, "mc.display");
    tree->nodes[display].display = 1;
    int spaces = sip_mc_test_add(tree, display, SIP_MC_GROUP, "mc.spaces");
    int list = sip_mc_test_add(tree, spaces, SIP_MC_LIST, "mc.spaces.list");
    sip_mc_test_add(tree, list, SIP_MC_BUTTON, "");
    sip_mc_test_add(tree, list, SIP_MC_BUTTON, "");
}

TEST_FUNC(sip_focus_empty_space_uuid_uses_numeric_identity, {
    struct sip_focus_world world = sip_test_world();
    world.spaces[0].uuid[0] = '\0'; // macOS 27.2.1 initial desktop.
    TEST_CHECK(sip_focus_world_valid(&world), true);
    struct sip_focus_world changed = world;
    changed.spaces[1].uuid[0] = '\0';
    TEST_CHECK(sip_focus_world_valid(&changed), true); // Multiple absent UUIDs are not duplicates.
    TEST_CHECK(sip_focus_topology_equal(&world, &changed), false); // Losing a known UUID still cancels.
    changed = world;
    struct sip_focus_space first = changed.spaces[0];
    changed.spaces[0] = changed.spaces[1];
    changed.spaces[1] = first;
    TEST_CHECK(sip_focus_topology_equal(&world, &changed), false);
    changed = world;
    changed.spaces[1].id = changed.spaces[0].id;
    TEST_CHECK(sip_focus_world_valid(&changed), false);
    changed = world;
    strcpy(changed.spaces[0].uuid, changed.spaces[1].uuid);
    TEST_CHECK(sip_focus_world_valid(&changed), false);
    struct sip_mc_tree *tree = calloc(1, sizeof(*tree));
    TEST_CHECK(tree != NULL, true);
    if (tree) {
        struct sip_mc_match match = {0};
        sip_mc_test_tree(tree, false);
        TEST_CHECK(sip_mc_map_target(tree, &world, 3, &match), SIP_MC_READY);
        TEST_CHECK((int)match.ordinal, 0);
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_READY);
        TEST_CHECK((int)match.ordinal, 1);
        free(tree);
    }
    struct sip_focus_fake fake = sip_focus_fake_new();
    fake.world = world;
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    TEST_CHECK(sip_focus_begin(&controller, &ops, 3, sip_focus_fake_done, &fake), SIP_FOCUS_COMPLETE);
    TEST_CHECK(fake.opens + fake.presses + fake.cancels, 0);
})

TEST_FUNC(sip_focus_world_and_ax_identity_mapping, {
    struct sip_focus_world world = sip_test_world();
    TEST_CHECK(sip_focus_world_valid(&world), true);
    struct sip_focus_world changed = world;
    changed.spaces[1].id = changed.spaces[0].id;
    TEST_CHECK(sip_focus_world_valid(&changed), false);
    changed = world;
    changed.spaces[1].uuid[0] = 'X';
    TEST_CHECK(sip_focus_topology_equal(&world, &changed), false);
    changed = world;
    changed.displays[0].visible = 20;
    TEST_CHECK(sip_focus_topology_equal(&world, &changed), true);
    struct sip_mc_tree *tree = calloc(1, sizeof(*tree));
    TEST_CHECK(tree != NULL, true);
    if (tree) {
        struct sip_mc_match match = {0};
        sip_mc_test_tree(tree, true);
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_READY);
        TEST_CHECK((int)match.ordinal, 1);
        TEST_CHECK((int)match.button_node, 6);
        sip_mc_test_tree(tree, false);
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_READY);
        TEST_CHECK((int)match.button_node, 5);
        tree->nodes[5].press = false;
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_INVALID);
        tree->nodes[5].press = true;
        --tree->count;
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_WAIT);
        sip_mc_test_tree(tree, false);
        world.spaces[0].user = false; // Fullscreen still occupies its ordinal.
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_READY);
        TEST_CHECK((int)match.ordinal, 1);
        TEST_CHECK(sip_mc_map_target(tree, &world, 3, &match), SIP_MC_INVALID);
        world = sip_test_world();
        world.displays[1].bounds = world.displays[0].bounds;
        tree->nodes[1].display = 0;
        tree->nodes[1].has_bounds = true;
        tree->nodes[1].bounds = world.displays[0].bounds;
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_INVALID);
        tree->nodes[1].display = 1;
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_READY);
        memset(tree, 0, sizeof(*tree));
        tree->pid = 100;
        sip_mc_test_add(tree, -1, SIP_MC_GROUP, "mc"); // Empty Dock stub is not success.
        TEST_CHECK(sip_mc_map_target(tree, &world, 20, &match), SIP_MC_WAIT);
        free(tree);
    }
})

TEST_FUNC(sip_focus_only_observed_arrival_completes, {
    struct sip_focus_fake fake = sip_focus_fake_new();
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    TEST_CHECK(sip_focus_begin(&controller, &ops, 3, sip_focus_fake_done, &fake), SIP_FOCUS_COMPLETE);
    TEST_CHECK(fake.opens + fake.completions, 0);
    fake.ready = false;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    TEST_CHECK(fake.opens, 1);
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.presses + fake.completions, 0);
    fake.ready = true;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.presses, 1);
    TEST_CHECK(fake.completions, 0);
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 0); // Accepted action without placement is still pending.
    fake.world.displays[0].visible = 20;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 0); // Overlay must also have exited.
    fake.world.mission_control = false;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, true);
    TEST_CHECK(fake.releases, 1);
    TEST_CHECK(fake.cancels, 0);
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
})

TEST_FUNC(sip_focus_preflight_preserves_user_mission_control, {
    struct sip_focus_fake fake = sip_focus_fake_new();
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    fake.world.trusted = false;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    TEST_CHECK(strstr(controller.error, "not trusted for Accessibility") != NULL, true);
    fake.world.trusted = true;
    uint64_t saved = fake.world.spaces[1].id;
    fake.world.spaces[1].id = 0;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    TEST_CHECK(strcmp(controller.error, "Invalid numeric Space ID."), 0);
    fake.world.spaces[1].id = saved;
    struct sip_focus_space original = fake.world.spaces[1];
    memset(fake.world.spaces[1].uuid, 'x', sizeof(fake.world.spaces[1].uuid));
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    TEST_CHECK(strcmp(controller.error, "Invalid Space UUID string."), 0);
    fake.world.spaces[1] = original;
    TEST_CHECK(sip_focus_begin_on_display(&controller, &ops, 20, 2, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    fake.world.mission_control = true;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    fake.world.mission_control = false;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 99, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    fake.world.spaces[1].user = false;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    fake.world.spaces[1].user = true;
    fake.capture_ok = false;
    strcpy(fake.world.diagnostic, "WindowManager AX root children (-25204).");
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    TEST_CHECK(strcmp(controller.error, fake.world.diagnostic), 0);
    TEST_CHECK(fake.opens + fake.presses + fake.cancels + fake.completions, 0);
})

TEST_FUNC(sip_focus_cancels_on_input_topology_and_provider_changes, {
    struct sip_focus_fake fake = sip_focus_fake_new();
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    ++fake.world.input;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.presses + fake.cancels, 0);
    fake = sip_focus_fake_new();
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    fake.world.providers[1] = 201;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.presses + fake.cancels, 0);
    fake = sip_focus_fake_new();
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    fake.world.spaces[1].uuid[0] = 'X';
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.presses + fake.cancels, 0);
    fake = sip_focus_fake_new();
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    sip_focus_observe(&controller, controller.generation);
    fake.alive = false;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.presses, 1);
    TEST_CHECK(fake.releases, 1);
    TEST_CHECK(fake.cancels, 0);
})

TEST_FUNC(sip_focus_timeouts_rejection_and_stale_generations, {
    struct sip_focus_fake fake = sip_focus_fake_new();
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    fake.ready = false;
    fake.cancel_ok = false;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    uint64_t old = controller.generation;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 40, sip_focus_fake_done, &fake), SIP_FOCUS_FAILED);
    TEST_CHECK(controller.sid == 20, true);
    fake.now = controller.deadline;
    sip_focus_observe(&controller, old);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.cancels, 1);
    TEST_CHECK(strstr(fake.message, "may remain open") != NULL, true);
    fake = sip_focus_fake_new();
    fake.press_ok = false;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    sip_focus_observe(&controller, old);
    TEST_CHECK(fake.presses + fake.completions, 0);
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.presses, 1);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.releases, 1);
    TEST_CHECK(fake.cancels, 1);
})

TEST_FUNC(sip_focus_observes_arrival_after_later_input, {
    struct sip_focus_fake fake = sip_focus_fake_new();
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.presses, 1);

    ++fake.world.input;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 0);
    fake.capture_ok = false;
    fake.world.input_raced_capture = true;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 0);
    fake.capture_ok = true;
    fake.world.input_raced_capture = false;
    fake.world.displays[0].visible = 20;
    fake.world.mission_control = false;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.success, true);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.presses, 1);
    TEST_CHECK(fake.cancels, 0);
})

TEST_FUNC(sip_focus_after_press_input_preserves_mission_control_on_timeout, {
    struct sip_focus_fake fake = sip_focus_fake_new();
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.presses, 1);
    ++fake.world.input;
    fake.now = controller.deadline;
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(strstr(fake.message, "Timed out") != NULL, true);
    TEST_CHECK(fake.presses, 1);
    TEST_CHECK(fake.cancels, 0);
})

TEST_FUNC(sip_focus_rechecks_after_locating_before_press, {
    struct sip_focus_fake fake = sip_focus_fake_new();
    struct sip_focus_ops ops = sip_focus_fake_ops(&fake);
    struct sip_focus_controller controller = {0};
    fake.change_on_read = 3;
    TEST_CHECK(sip_focus_begin(&controller, &ops, 20, sip_focus_fake_done, &fake), SIP_FOCUS_PENDING);
    sip_focus_observe(&controller, controller.generation);
    TEST_CHECK(fake.reads, 3);
    TEST_CHECK(fake.presses, 0);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.releases, 1);
    TEST_CHECK(fake.cancels, 0);
})
