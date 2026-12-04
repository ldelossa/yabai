unsigned char __src_osax_payload[1];
unsigned int __src_osax_payload_len;
unsigned char __src_osax_loader[1];
unsigned int __src_osax_loader_len;

#include "../../src/manifest.m"

#define TEST_SIG(name) bool test_##name(void)
typedef TEST_SIG(function);

#define TEST_FUNC(name, code) static TEST_SIG(name) { char *test_name = #name; bool result = true; {code} return result; }
#define TEST_CHECK(r, e) if ((r) != (e)) { printf("                   \e[1;33m%s\e[m\e[1;31m#%d %s == %s\e[m \e[1;31m(%d == %d)\e[m\n", test_name, __LINE__, #r, #e, r, e); result = false; }

#include "area.c"
#include "command_palette.c"
#include "scratch_stack.c"
#include "stack_order.c"
#include "sa_protocol.c"
#include "scratchpad_visibility.c"
#include "sip_fallbacks.c"
#include "sip_space_focus.c"
#include "sip_space_service.c"
#include "sip_scratch.c"
#include "sip_palette_response.c"
#include "sip_scratch_service.c"
#include "sip_scratch_native.c"
#include "osax_compat.c"
#include "modal_style.c"
#include "native_palette_layout.c"
#include "native_rename.c"
#include "workspace_chooser_refresh.c"

#define TEST_ENTRY(name) { #name, test_##name },
#define TEST_LIST                                              \
    TEST_ENTRY(display_area_is_in_direction)                   \
    TEST_ENTRY(closest_display_in_direction)                   \
    TEST_ENTRY(command_palette_action_lookup)                  \
    TEST_ENTRY(command_palette_action_search)                  \
    TEST_ENTRY(command_palette_message_construction)           \
    TEST_ENTRY(command_palette_catalog_integrity)              \
    TEST_ENTRY(space_workflow_layout_cycle)                    \
    TEST_ENTRY(command_palette_scratchpad_add_resolution)      \
    TEST_ENTRY(scratch_stack_frame_is_initialized_once)        \
    TEST_ENTRY(scratch_stack_tracks_membership_and_mru)        \
    TEST_ENTRY(scratch_stack_lookup_by_label)                  \
    TEST_ENTRY(scratch_stack_removal_preserves_frame)          \
    TEST_ENTRY(window_node_reorder_preserves_order)             \
    TEST_ENTRY(scratch_visibility_selection_and_pinning)       \
    TEST_ENTRY(scratch_visibility_transaction_and_noops)        \
    TEST_ENTRY(scratch_visibility_preflight_and_rollback)        \
    TEST_ENTRY(scratch_visibility_native_ax_roundtrip)           \
    TEST_ENTRY(scratch_visibility_native_policy_and_spaces)      \
    TEST_ENTRY(scratch_visibility_native_events_and_destroy)     \
    TEST_ENTRY(scratch_visibility_native_assignment_removal_recovery) \
    TEST_ENTRY(scratch_visibility_config_and_palette_failure)    \
    TEST_ENTRY(scratch_visibility_transfer_failure_preserves_original) \
    TEST_ENTRY(sip_policy_startup_csr_detection)                \
    TEST_ENTRY(sip_policy_auto_overrides_use_startup_snapshot)   \
    TEST_ENTRY(sip_policy_selection_and_reservations)            \
    TEST_ENTRY(sip_policy_all_sa_writes_are_denied)               \
    TEST_ENTRY(sip_policy_frame_paths_bypass_proxies)             \
    TEST_ENTRY(sip_policy_rejects_before_layout_or_metadata_changes) \
    TEST_ENTRY(sip_policy_config_and_legacy_selector_gating)      \
    TEST_ENTRY(sip_policy_mode_changes_require_restored_idle_stacks) \
    TEST_ENTRY(sip_focus_empty_space_uuid_uses_numeric_identity) \
    TEST_ENTRY(sip_focus_world_and_ax_identity_mapping)          \
    TEST_ENTRY(sip_focus_only_observed_arrival_completes)         \
    TEST_ENTRY(sip_focus_preflight_preserves_user_mission_control) \
    TEST_ENTRY(sip_focus_cancels_on_input_topology_and_provider_changes) \
    TEST_ENTRY(sip_focus_timeouts_rejection_and_stale_generations) \
    TEST_ENTRY(sip_focus_rechecks_after_locating_before_press)    \
    TEST_ENTRY(sip_focus_observes_arrival_after_later_input)      \
    TEST_ENTRY(sip_focus_after_press_input_preserves_mission_control_on_timeout) \
    TEST_ENTRY(sip_scratch_waits_for_placement_then_visibility)   \
    TEST_ENTRY(sip_scratch_partial_or_unavailable_move_never_restores) \
    TEST_ENTRY(sip_scratch_failed_write_rolls_back_attempted_members) \
    TEST_ENTRY(sip_scratch_cancellation_and_identity_prevent_commit) \
    TEST_ENTRY(sip_scratch_toggle_sticky_noop_and_stale_generation) \
    TEST_ENTRY(sip_scratch_capability_preflight_before_any_mutation) \
    TEST_ENTRY(sip_scratch_service_serializes_and_ignores_stale_timers) \
    TEST_ENTRY(sip_scratch_socket_and_captured_owners_wait_for_observation) \
    TEST_ENTRY(sip_scratch_native_ui_generation_and_disconnected_failure) \
    TEST_ENTRY(sip_scratch_native_commit_waits_and_preserves_restore_frames) \
    TEST_ENTRY(sip_scratch_native_reused_identity_and_late_events_are_fenced) \
    TEST_ENTRY(sip_service_preflight_query_never_opens_mission_control) \
    TEST_ENTRY(sip_service_reserves_mode_and_coalesces_notifications) \
    TEST_ENTRY(sip_service_native_completion_respects_ui_owner)   \
    TEST_ENTRY(sip_service_cli_socket_stays_open_until_observed_result) \
    TEST_ENTRY(sip_service_rejects_ambiguous_display_and_chained_focus) \
    TEST_ENTRY(sip_captured_palette_preserves_response_and_request_until_done) \
    TEST_ENTRY(sip_captured_palette_failure_and_stale_ui_cleanup) \
    TEST_ENTRY(sa_handshake_framing)                            \
    TEST_ENTRY(sa_capability_preflight)                         \
    TEST_ENTRY(sa_handshake_socket_errors)                      \
    TEST_ENTRY(space_workflow_create_lifecycle)                 \
    TEST_ENTRY(space_workflow_relabel_applies_synchronously)     \
    TEST_ENTRY(osax_pattern_bounds_and_uniqueness)              \
    TEST_ENTRY(osax_profile_and_pointer_decode)                 \
    TEST_ENTRY(osax_beta_profiles_are_strict)                    \
    TEST_ENTRY(osax_space_selector_and_storage_guards)          \
    TEST_ENTRY(osax_focus_list_ownership)                        \
    TEST_ENTRY(modal_style_width_metrics)                        \
    TEST_ENTRY(modal_style_list_height_bounds)                   \
    TEST_ENTRY(modal_style_state_wrappers)                      \
    TEST_ENTRY(native_palette_row_view_teardown)                \
    TEST_ENTRY(native_palette_short_lists_fit_after_layout)     \
    TEST_ENTRY(native_palette_inset_negative_control)           \
    TEST_ENTRY(native_palette_capped_lists_scroll_after_layout)  \
    TEST_ENTRY(native_palette_shrinks_back_to_two_rows)          \
    TEST_ENTRY(native_rename_inline_controls_fit)                \
    TEST_ENTRY(native_rename_errors_scroll_and_shrink)           \
    TEST_ENTRY(native_rename_actions_and_teardown)                \
    TEST_ENTRY(native_rename_controller_routes_keys)            \
    TEST_ENTRY(workspace_chooser_refreshes_labels_without_reopening)

static struct {
    char *name;
    test_function *func;
} tests[] = {
    TEST_LIST
};

int main(int argc, char **argv)
{
    int succeeded = 0;
    int failed = 0;
    int total = array_count(tests);
    printf("\e[1;34m -- Running %d tests\e[m\n\n", total);

    uint64_t cpu_freq  = read_cpu_freq();
    uint64_t begin_tsc = read_cpu_timer();

    for (int i = 0; i < total; ++i) {
        uint64_t tsc = read_cpu_timer();
        bool result = tests[i].func();
        double ms_elapsed = 1000.0 * (double)(read_cpu_timer() - tsc) / (double)cpu_freq;

        printf("(%0.4fms) %s \e[1;33m%s\e[m\n", ms_elapsed, result ? "\e[1;32msuccess\e[m" : " \e[1;31mfailed\e[m", tests[i].name);
        if (result) ++succeeded; else ++failed;
    }

    double ms_elapsed = 1000.0 * (double)(read_cpu_timer() - begin_tsc) / (double)cpu_freq;
    printf("\n\e[1;34m -- Completed (%0.4fms)\e[m\n", ms_elapsed);
    printf("\t%d \e[1;32msucceeded\e[m\n", succeeded);
    printf("\t%d \e[1;31mfailed\e[m\n", failed);
    printf("\t%d \e[1;33mtotal\e[m\n", total);

    return total == succeeded ? EXIT_SUCCESS : EXIT_FAILURE;
}
