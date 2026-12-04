"""Source wiring complements to synthetic focus/AX/socket tests; never opens UI."""
from pathlib import Path
import unittest
from test_sip_fallbacks_policy import body

SRC = Path(__file__).resolve().parents[2] / 'src'


class SipSpaceFocusStructure(unittest.TestCase):
    def test_native_adapter_is_semantic_bounded_and_noninjecting(self):
        text = (SRC / 'sip_mission_control.m').read_text()
        self.assertIn('com.apple.dock', text)
        self.assertIn('com.apple.WindowManager', text)
        self.assertIn('SIP_MC_MAX_NODES', text)
        self.assertIn('AXUIElementSetMessagingTimeout', text)
        self.assertIn('kAXPressAction', text)
        self.assertNotIn('kAXTitleAttribute', text)
        self.assertNotIn('CGEventPost', text)
        self.assertNotIn('CGWarpMouseCursorPosition', text)
        self.assertNotIn('scripting_addition_', text)
        cancel = body('sip_mission_control.m', 'sip_native_cancel')
        self.assertIn('kAXCancelAction', cancel)
        self.assertNotIn('CoreDockSendNotification', cancel)

    def test_cli_file_and_native_generation_ownership_are_wired(self):
        event = (SRC / 'event_loop.c').read_text()
        self.assertIn('if (!message_response_is_deferred(rsp))', event)
        focus = body('message.c', 'message_sip_focus')
        self.assertIn('sip_space_focus_request_for_display', focus)
        self.assertIn('g_sip_deferred_response = rsp', focus)
        self.assertIn('chained operations', focus)
        completion = body('message.c', 'message_sip_focus_completed')
        self.assertIn('g_sip_deferred_response = NULL', completion)
        self.assertEqual(completion.count('fclose(rsp)'), 1)
        self.assertIn('g_sip_response_completion = NULL', completion)
        capture = body('command_palette.m', 'command_palette_execute_request')
        self.assertIn('if (command_palette_defer_action_result(rsp, request)) return;', capture)
        deferred = body('command_palette.m', 'command_palette_defer_action_result')
        self.assertIn('message_response_attach_completion', deferred)
        native_done = body('command_palette.m', 'command_palette_sip_ipc_completed')
        self.assertIn('free(request)', native_done)
        self.assertIn('space_workflow_focus_result_generation()', native_done)
        native = body('space_workflow.m', 'space_workflow_sip_completed')
        self.assertIn('g_space_workflow_focus_generation', native)
        self.assertIn('g_sip_focus_deliver', native)
        palette = (SRC / 'command_palette.m').read_text()
        self.assertGreaterEqual(palette.count('space_workflow_invalidate_focus_result();'), 3)

    def test_selection_routes_share_service_not_optimistic_success(self):
        self.assertIn('sip_space_focus_request(', body('space_manager.c', 'space_manager_focus_space'))
        self.assertIn('SPACE_OP_ERROR_PENDING', body('space_manager.c', 'space_manager_focus_space'))
        self.assertIn('sip_space_focus_request_for_display', body('display_manager.c', 'display_manager_focus_space'))
        self.assertIn('space_workflow_sip_focus', body('space_workflow.m', 'space_workflow_handle_request'))
        island = (SRC / 'status_island.m').read_text()
        self.assertIn('space_workflow_submit(COMMAND_PALETTE_NATIVE_SPACE_CHOOSE, sid, NULL)', island)
        model = (SRC / 'sip_space_focus.c').read_text()
        self.assertNotIn('g_space_manager.current_space_id', model)
        self.assertNotIn('g_space_manager.last_space_id', model)

    def test_service_has_generation_coalescing_and_balanced_reservation(self):
        text = (SRC / 'sip_mission_control.m').read_text()
        self.assertIn('!g_sip_focus_tick_pending', text)
        self.assertIn('generation != g_sip_focus_controller.generation', text)
        self.assertIn('sip_fallbacks_begin_operation()', text)
        self.assertIn('sip_fallbacks_end_operation()', text)
        model = body('sip_space_focus.c', 'sip_focus_topology_equal')
        self.assertIn('provider_count', model)
        self.assertIn('providers[i]', model)


if __name__ == '__main__':
    unittest.main()
