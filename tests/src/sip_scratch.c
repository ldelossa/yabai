struct sip_scratch_fake {
    struct sip_focus_world world;
    struct sip_scratch_member_state members[3];
    uint64_t now;
    bool readable, move_ok, auto_move, auto_write, apply_failed, commit_ok;
    int move_limit, moves, writes, commits, releases, completions, fail_write, reject_from;
    uint64_t requested_target;
    size_t requested_count;
    bool success;
    char message[384];
};
static struct sip_scratch_fake sip_scratch_fake_new(void)
{
    struct sip_scratch_fake fake = {0};
    fake.world = sip_test_world();
    fake.readable = fake.move_ok = fake.commit_ok = true;
    fake.move_limit = -1;
    for (int i = 0; i < 3; ++i) {
        fake.members[i].wid = i + 1;
        fake.members[i].identity = i + 100;
        fake.members[i].space = 20;
        fake.members[i].valid = fake.members[i].writable = true;
        fake.members[i].hidden = i < 2;
    }
    return fake;
}
static uint64_t sip_scratch_fake_now(void *context) { return ((struct sip_scratch_fake *)context)->now; }
static bool sip_scratch_fake_capture(void *context, struct sip_focus_world *world, struct sip_scratch_member_state *members, size_t count)
{
    struct sip_scratch_fake *fake = context;
    *world = fake->world;
    memcpy(members, fake->members, count * sizeof(*members));
    return fake->readable;
}
static bool sip_scratch_fake_move(void *context, uint64_t target, const uint32_t *ids, size_t count)
{
    struct sip_scratch_fake *fake = context;
    ++fake->moves;
    fake->requested_target = target;
    fake->requested_count = count;
    if (fake->auto_move) {
        for (size_t i = 0; i < count; ++i) {
            if (fake->move_limit < 0 || (int)i < fake->move_limit) fake->members[ids[i] - 1].space = target;
        }
    }
    return fake->move_ok;
}
static bool sip_scratch_fake_write(void *context, size_t index, bool hidden)
{
    struct sip_scratch_fake *fake = context;
    assert(index < 2); // A non-scratch sibling is never a mutation target.
    ++fake->writes;
    bool failed = fake->writes == fake->fail_write || (fake->reject_from && fake->writes >= fake->reject_from);
    if (fake->auto_write && (!failed || fake->apply_failed)) fake->members[index].hidden = hidden;
    return !failed;
}
static bool sip_scratch_fake_commit(void *context, bool hidden, const struct sip_focus_world *world)
{
    (void)hidden; (void)world;
    struct sip_scratch_fake *fake = context;
    ++fake->commits;
    return fake->commit_ok;
}
static void sip_scratch_fake_release(void *context, bool success)
{
    (void)success;
    ++((struct sip_scratch_fake *)context)->releases;
}
static void sip_scratch_fake_done(void *context, bool success, const char *message)
{
    struct sip_scratch_fake *fake = context;
    ++fake->completions;
    fake->success = success;
    snprintf(fake->message, sizeof(fake->message), "%s", message);
}
static struct sip_scratch_ops sip_scratch_fake_ops(struct sip_scratch_fake *fake)
{
    return (struct sip_scratch_ops){ .context = fake, .now = sip_scratch_fake_now, .capture = sip_scratch_fake_capture,
        .move = sip_scratch_fake_move, .write = sip_scratch_fake_write, .commit = sip_scratch_fake_commit,
        .release = sip_scratch_fake_release };
}

TEST_FUNC(sip_scratch_waits_for_placement_then_visibility, {
    struct sip_scratch_fake fake = sip_scratch_fake_new();
    struct sip_scratch_ops ops = sip_scratch_fake_ops(&fake);
    struct sip_scratch_controller controller = {0};
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    TEST_CHECK(fake.moves, 1);
    TEST_CHECK(fake.requested_target == 3, true);
    TEST_CHECK((int)fake.requested_count, 2);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.writes + fake.commits + fake.completions, 0);
    fake.members[0].space = fake.members[1].space = 3;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.writes, 2);
    TEST_CHECK(fake.commits + fake.completions, 0);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.commits + fake.completions, 0);
    fake.members[0].hidden = fake.members[1].hidden = false;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.commits, 1);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, true);
    TEST_CHECK(fake.releases, 1);
    TEST_CHECK(fake.members[2].hidden, false);
    TEST_CHECK(fake.members[2].space == 20, true);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
})

TEST_FUNC(sip_scratch_partial_or_unavailable_move_never_restores, {
    struct sip_scratch_fake fake = sip_scratch_fake_new();
    struct sip_scratch_ops ops = sip_scratch_fake_ops(&fake);
    struct sip_scratch_controller controller = {0};
    fake.move_ok = false;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_FAILED);
    TEST_CHECK(fake.writes + fake.commits + fake.completions, 0);
    fake = sip_scratch_fake_new();
    fake.auto_move = true;
    fake.move_limit = 1;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.writes + fake.commits, 0);
    fake.now = controller.deadline;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.writes + fake.commits, 0);
    TEST_CHECK(fake.members[0].space == 3 && fake.members[1].space == 20, true);
    TEST_CHECK(fake.members[0].hidden && fake.members[1].hidden, true);
    TEST_CHECK(strstr(fake.message, "Placement may be partial") != NULL, true);
})

TEST_FUNC(sip_scratch_failed_write_rolls_back_attempted_members, {
    struct sip_scratch_fake fake = sip_scratch_fake_new();
    fake.members[0].space = fake.members[1].space = 3;
    fake.auto_write = fake.apply_failed = true;
    fake.fail_write = 2;
    struct sip_scratch_ops ops = sip_scratch_fake_ops(&fake);
    struct sip_scratch_controller controller = {0};
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    TEST_CHECK(controller.phase, SIP_SCRATCH_ROLLBACK);
    TEST_CHECK(fake.writes, 4);
    TEST_CHECK(fake.commits + fake.completions, 0);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 0);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.members[0].hidden && fake.members[1].hidden, true);
    TEST_CHECK(fake.members[2].hidden, false);
    TEST_CHECK(strstr(fake.message, "Original visibility observed") != NULL, true);
    fake = sip_scratch_fake_new();
    fake.members[0].space = fake.members[1].space = 3;
    fake.reject_from = 1;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    fake.now = controller.deadline;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(strstr(fake.message, "Rollback incomplete") != NULL, true);
})

TEST_FUNC(sip_scratch_cancellation_and_identity_prevent_commit, {
    struct sip_scratch_fake fake = sip_scratch_fake_new();
    struct sip_scratch_ops ops = sip_scratch_fake_ops(&fake);
    struct sip_scratch_controller controller = {0};
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    ++fake.world.input;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.writes + fake.commits, 0);
    fake = sip_scratch_fake_new();
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    ++fake.members[1].identity;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.writes + fake.commits, 0);
    fake = sip_scratch_fake_new();
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    fake.world.displays[0].visible = 20;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.writes + fake.commits, 0);
})

TEST_FUNC(sip_scratch_toggle_sticky_noop_and_stale_generation, {
    struct sip_scratch_fake fake = sip_scratch_fake_new();
    struct sip_scratch_ops ops = sip_scratch_fake_ops(&fake);
    struct sip_scratch_controller controller = {0};
    fake.members[0].sticky = true;
    fake.members[1].space = 3;
    fake.auto_write = true;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    TEST_CHECK(fake.moves, 0);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.success, true);
    uint64_t old = controller.generation;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_TOGGLE, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    TEST_CHECK(controller.hidden, true);
    sip_scratch_observe(&controller, old);
    TEST_CHECK(fake.completions, 1);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 2);
    TEST_CHECK(fake.success, true);
    TEST_CHECK(fake.members[0].hidden && fake.members[1].hidden, true);
    int writes = fake.writes;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_HIDE, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.writes, writes);
    TEST_CHECK(fake.moves, 0);
})

TEST_FUNC(sip_scratch_capability_preflight_before_any_mutation, {
    struct sip_scratch_fake fake = sip_scratch_fake_new();
    struct sip_scratch_ops ops = sip_scratch_fake_ops(&fake);
    struct sip_scratch_controller controller = {0};
    fake.members[1].writable = false;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_FAILED);
    TEST_CHECK(fake.moves + fake.writes + fake.commits, 0);
    fake.members[1].writable = true;
    fake.members[1].wid = fake.members[0].wid;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_FAILED);
    fake.members[1].wid = 2;
    fake.members[1].valid = false;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_FAILED);
    TEST_CHECK(fake.moves + fake.writes, 0);
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 33, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_FAILED);
    fake = sip_scratch_fake_new();
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_PENDING);
    fake.members[0].space = fake.members[1].space = 3;
    fake.members[1].writable = false;
    sip_scratch_observe(&controller, controller.generation);
    TEST_CHECK(fake.completions, 1);
    TEST_CHECK(fake.success, false);
    TEST_CHECK(fake.writes + fake.commits, 0);
    fake = sip_scratch_fake_new();
    fake.now = UINT64_MAX;
    TEST_CHECK(sip_scratch_begin(&controller, &ops, 2, SIP_SCRATCH_SHOW, sip_scratch_fake_done, &fake), SIP_SCRATCH_FAILED);
    TEST_CHECK(fake.moves + fake.writes + fake.commits, 0);
})
