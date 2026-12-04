"""Structural complements to injected native policy tests, with no desktop calls."""
from pathlib import Path
import re
import unittest

SRC = Path(__file__).resolve().parents[2] / 'src'


def body(file, name):
    text = (SRC / file).read_text()
    match = re.search(r'^.*\b' + re.escape(name) + r'\([^\n]*\)\n\{', text, re.M)
    if not match:
        raise AssertionError(name)
    start = text.index('{', match.start())
    level = 0
    for pos in range(start, len(text)):
        if text[pos] == '{':
            level += 1
        elif text[pos] == '}':
            level -= 1
            if not level:
                return text[start + 1:pos]
    raise AssertionError('unterminated ' + name)


class SipFallbackPolicyStructure(unittest.TestCase):
    def test_mutation_guard_precedes_transport_and_preflight(self):
        guarded = body('sa.m', 'scripting_addition_send_bytes')
        self.assertLess(guarded.index('sip_fallbacks_enabled()'), guarded.index('g_sa_payload_transport'))
        self.assertNotIn('scripting_addition_request_handshake', guarded)
        names = re.findall(r'^bool (scripting_addition_\w+)\(', (SRC / 'sa.h').read_text(), re.M)
        builders = [n for n in names if n not in ('scripting_addition_available', 'scripting_addition_reject_sip_mode')]
        self.assertEqual(len(builders), 18)
        for name in builders:
            self.assertIn('sa_payload_send(', body('sa.m', name), name)
        ordered = body('sa.m', 'scripting_addition_order_window_in')
        self.assertLess(ordered.index('sip_fallbacks_enabled()'), ordered.index('SLSWindowIsOrderedIn'))

    def test_unverified_transfers_and_gestures_stop_at_entry(self):
        for name in ('space_manager_move_window_to_space', 'space_manager_move_window_list_to_space',
                     'space_manager_focus_space_using_gesture'):
            guarded = body('space_manager.c', name)
            self.assertRegex(guarded, r'^\s*if \(sip_fallbacks_enabled\(\)\) return(?: false)?;')
        for name in ('space_manager_swap_space_with_space_on_display', 'space_manager_swap_space_with_space',
                     'space_manager_move_space_to_space', 'space_manager_move_space_to_display',
                     'space_manager_switch_space', 'space_manager_destroy_space', 'space_manager_add_space'):
            guarded = body('space_manager.c', name)
            self.assertRegex(guarded, r'^\s*if \(sip_fallbacks_enabled\(\)\) \{')
            self.assertIn('SPACE_OP_ERROR_SCRIPTING_ADDITION', guarded[:220])
        transfer = body('window_manager.c', 'window_manager_send_window_to_space')
        self.assertLess(transfer.index('if (sip_fallbacks_enabled()) return false;'), transfer.index('window_space('))
        cleaner = body('space_cleaner.m', 'space_cleaner_run')
        self.assertRegex(cleaner, r'^\s*if \(sip_fallbacks_enabled\(\) \|\| !g_space_cleaner_enabled\) return;')

    def test_explicit_requests_and_automatic_frames_have_policy_guards(self):
        config = body('message.c', 'handle_domain_config')
        self.assertIn('sip_fallbacks_reject_config(rsp, command, message)', config)
        self.assertIn('COMMAND_CONFIG_SIP_FALLBACKS', config)
        window = body('message.c', 'handle_domain_window')
        self.assertIn('sip_fallbacks_reject_window(rsp, command, message)', window)
        for name in ('window_manager_animate_window_list', 'window_manager_animate_window'):
            self.assertIn('sip_fallbacks_animation_duration(', body('window_manager.c', name))
        worker = body('window_manager.c', 'window_manager_animate_window_list_async')
        self.assertLess(worker.index('sip_fallbacks_enabled()'), worker.index('g_window_animation_async('))
        self.assertIn('g_window_frame_apply(', worker)

    def test_auto_is_resolved_before_daemon_side_effects(self):
        main = body('yabai.c', 'main')
        initialize = 'sip_fallbacks_initialize(scripting_addition_is_sip_friendly());'
        self.assertEqual(main.count(initialize), 1)
        for start in ('event_loop_begin(', 'window_manager_begin(', 'exec_config_file('):
            self.assertLess(main.index(initialize), main.index(start))
        config = body('message.c', 'handle_domain_config')
        # Other settings may legitimately make their own SIP check.
        fallback = config.split('token_equals(command, COMMAND_CONFIG_SIP_FALLBACKS)', 1)[1].split('} else if (token_equals(command,', 1)[0]
        self.assertIn('sip_fallbacks_auto_enabled()', fallback)
        self.assertIn('window_manager_set_sip_fallbacks(', fallback)
        for probe in ('csr_get_active_config', 'scripting_addition_is_sip_friendly', 'scripting_addition_available'):
            self.assertNotIn(probe, fallback)

    def test_flag_and_deprecated_selector_docs_match(self):
        root = SRC.parent
        readme = (root / 'README.md').read_text()
        asciidoc = (root / 'doc/yabai.asciidoc').read_text()
        roff = (root / 'doc/yabai.1').read_text()
        self.assertIn('config sip-fallbacks auto', readme)
        self.assertIn('config sip-fallbacks on', readme)
        self.assertIn('config sip-fallbacks off', readme)
        self.assertIn('*sip-fallbacks*', asciidoc)
        self.assertIn('sip\\-fallbacks', roff)
        for text in (readme, asciidoc, roff):
            self.assertIn('effective backend', text)
            self.assertNotIn('otherwise Accessibility minimization', text)


if __name__ == '__main__':
    unittest.main()
