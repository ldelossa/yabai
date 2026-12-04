"""Structural call-site guards supplement injected behavioral tests, not live AX proof."""
import pathlib
import unittest

SRC = pathlib.Path(__file__).resolve().parents[2] / 'src'


def function(text, start, end):
    return text.split(start, 1)[1].split(end, 1)[0]


class SipScratchGuards(unittest.TestCase):
    def test_bridge_is_candidate_only_without_privileged_fallback(self):
        native = (SRC / 'sip_scratch_native.m').read_text()
        move = function(native, 'static bool sip_scratch_native_move(', 'static bool sip_scratch_native_ready(')
        self.assertIn('SLSPerformAsynchronousBridgedWindowManagementOperation(operation)', move)
        self.assertIn('instancesRespondToSelector:selector', move)
        self.assertIn('Queued is not moved', move)
        for forbidden in ('scripting_addition_', 'SLSMoveWindowsToManagedSpace(', 'SLSSetWindowListWorkspace',
                          'SLSSpaceSetCompatID', 'CGEventPost', 'kAXHiddenAttribute'):
            self.assertNotIn(forbidden, native)
        self.assertIn('g_sip_scratch_world', native)
        self.assertIn('AXUIElementSetMessagingTimeout', native)

    def test_observed_placement_gates_restore_and_focus(self):
        model = (SRC / 'sip_scratch.c').read_text()
        moving = function(model, 'if (controller->phase == SIP_SCRATCH_MOVING)', 'if (!controller->hidden')
        self.assertLess(moving.index('sip_scratch_on_target'), moving.index('sip_scratch_issue_visibility'))
        self.assertIn('members[i].identity != controller->before[i].identity', model)
        self.assertIn('controller->attempted[i] = true;', model)
        self.assertIn('controller->before[i].hidden', model)
        native = (SRC / 'sip_scratch_native.m').read_text()
        commit = function(native, 'static bool sip_scratch_native_commit(', 'static void sip_scratch_native_release(')
        self.assertLess(commit.index('sip_scratch_native_ready'), commit.index('g_scratchpad_io.frame'))
        self.assertLess(commit.rindex('sip_scratch_native_ready', 0, commit.index('g_scratchpad_io.focus')), commit.index('g_scratchpad_io.focus'))
        self.assertGreater(commit.index('stack->node.area = area'), commit.index('g_scratchpad_io.focus'))
        self.assertNotIn('restore_frame =', commit)

    def test_all_user_routes_defer_the_existing_response_owner(self):
        message = (SRC / 'message.c').read_text()
        for action in ('SHOW', 'HIDE', 'TOGGLE'):
            self.assertIn('message_sip_scratch(rsp, ', message)
            self.assertIn('SIP_SCRATCH_' + action + ', message)', message)
        helper = function(message, 'static void message_sip_scratch(', 'static bool sip_fallbacks_reject_config(')
        self.assertIn('message_sip_focus_completed, rsp', helper)
        self.assertIn('g_sip_deferred_response = rsp', helper)
        self.assertLess(helper.index('get_token(&remaining)'), helper.index('sip_scratch_request('))
        palette = (SRC / 'command_palette.m').read_text()
        self.assertIn('command_palette_sip_scratch(rsp, from_ui, target_label, SIP_SCRATCH_SHOW)', palette)
        self.assertIn('command_palette_sip_scratch(rsp, from_ui, target_label, SIP_SCRATCH_HIDE)', palette)
        self.assertIn('if (command_palette_defer_action_result(rsp, request)) return;', palette)
        callback = function(palette, 'static void command_palette_sip_scratch_done(', 'static void command_palette_sip_scratch(')
        self.assertIn('free(context)', callback)
        self.assertIn('space_workflow_focus_result_generation() == generation', callback)

    def test_owned_and_failed_events_do_not_represent_stacks(self):
        manager = (SRC / 'window_manager.c').read_text()
        for name, end in (
            ('window_manager_scratchpad_window_frame_changed', 'window_manager_remove_scratchpad_for_window'),
            ('window_manager_scratchpad_handle_window_focused', 'window_manager_update_scratchpad_selectors'),
            ('window_manager_scratchpad_handle_window_ordered', 'window_manager_scratchpad_minimize_event_is_current'),
            ('window_manager_scratchpad_handle_minimize_event', 'window_manager_scratchpad_recover_windows'),
        ):
            body = function(manager, name + '(', end)
            self.assertIn('operation_pending || scratchpad->operation_failed', body)
        adapter_tests = (SRC.parent / 'tests/src/sip_scratch_native.c').read_text()
        self.assertIn('scratch_io_setup_impl()', adapter_tests)
        self.assertIn('g_sip_scratch_world = sip_scratch_native_test_capture', adapter_tests)
        self.assertIn('.move = sip_scratch_native_test_move', adapter_tests)
        self.assertIn('g_sip_scratch_clamp = sip_scratch_native_test_clamp', adapter_tests)


if __name__ == '__main__':
    unittest.main()
