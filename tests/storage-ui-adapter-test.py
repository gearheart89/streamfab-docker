import importlib.util
import unittest
from pathlib import Path
from unittest.mock import MagicMock, Mock, patch

path = Path(__file__).resolve().parents[1] / 'rootfs/storage-ui-adapter.py'
spec = importlib.util.spec_from_file_location('storage_adapter', path)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class AdapterTests(unittest.TestCase):
    def setUp(self):
        self.ui = module.WineUI.__new__(module.WineUI)
        self.ui.app = '123'
        self.ui.timeout = 90
        self.ui.invoke = Mock()

    def test_probe_distinguishes_absent_from_inspection_error(self):
        self.ui.invoke.return_value = (0, 0, 0, 0, 0)
        self.assertTrue(self.ui.probe('save'))
        self.ui.invoke.return_value = (20, 0, 0, 0, 0)
        self.assertFalse(self.ui.probe('save'))
        self.ui.invoke.return_value = (6, 0, 0, 0, 0)
        with self.assertRaises(module.AdapterError): self.ui.probe('save')
        self.ui.invoke.return_value = (21, 0, 0, 0, 0)
        with self.assertRaises(module.AdapterError): self.ui.probe('save')

    def test_save_probe_uses_cache_only_after_cached_save(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=True)
        self.ui.invoke_cached = Mock(return_value=(0, 0, 0, 0, 0))
        self.ui.invoke_fresh = Mock(return_value=(20, 0, 0, 0, 0))
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        self.assertEqual(self.ui.invoke('probe-save')[0], 20)
        self.ui.invoke_cached.assert_not_called()
        self.assertEqual(self.ui.invoke('save')[0], 0)
        self.assertEqual(self.ui.invoke('probe-save')[0], 0)
        self.assertEqual(self.ui.invoke_cached.call_args_list[0].args, ('save',))
        self.assertEqual(self.ui.invoke_cached.call_args_list[1].args, ('probe-save',))

    def test_failed_input_request_fails_closed(self):
        self.ui.invoke.return_value = (30, 0, 0, 0, 0)
        with self.assertRaises(module.AdapterError): self.ui.action('save')

    def test_launcher_can_stay_running_while_report_arrives(self):
        self.ui.check = Mock()
        self.ui.desktop = '1920x1080'
        self.ui.directory = MagicMock()
        self.ui.counter = 0
        self.ui.launchers = []
        process = Mock()
        process.poll.return_value = None
        (self.ui.directory / '1.txt').read_text.return_value = (
            'result=24 hwnd=0000000000000000 count=0 major=0 state=0\n')
        with patch.object(module.subprocess, 'Popen', return_value=process) as launch:
            self.assertEqual(self.ui.invoke_fresh('find-app')[0], 24)
        launch.assert_called_once()
        process.wait.assert_not_called()

    def test_fresh_action_timeout_does_not_launch_twice(self):
        self.ui.check = Mock()
        self.ui.desktop = '1920x1080'
        self.ui.directory = MagicMock()
        self.ui.counter = 0
        self.ui.launch_driver = Mock()
        (self.ui.directory / '1.txt').read_text.side_effect = OSError()
        with patch.object(module.time, 'monotonic', side_effect=[0, 0, 66]), \
             patch.object(module.time, 'sleep'):
            with self.assertRaisesRegex(module.AdapterError, 'action outcome unknown'):
                self.ui.invoke_fresh('temp', '123')
        self.ui.launch_driver.assert_called_once()

    def test_cached_request_uses_atomic_request_and_matching_response(self):
        self.ui.check = Mock()
        self.ui.counter = 0
        self.ui.directory = MagicMock()
        response = self.ui.directory / 'response-1'
        response.read_text.return_value = 'result=0 rebuilt=1 nodes=99\n'
        with patch.object(module.os, 'replace') as replace:
            self.assertEqual(self.ui.invoke_cached('probe-temp'), (0, 0, 0, 0, 0))
        (self.ui.directory / 'request.tmp').write_text.assert_called_once_with(
            '1 probe-temp\n', encoding='ascii')
        replace.assert_called_once_with(self.ui.directory / 'request.tmp', self.ui.directory / 'request')

    def test_cached_timeout_never_retries_an_uncertain_action(self):
        self.ui.check = Mock()
        self.ui.counter = 0
        self.ui.directory = MagicMock()
        (self.ui.directory / 'response-1').read_text.side_effect = OSError()
        with patch.object(module.os, 'replace') as replace, \
             patch.object(module.time, 'monotonic', side_effect=[0, 0, 66]), \
             patch.object(module.time, 'sleep'):
            with self.assertRaisesRegex(module.AdapterError, 'outcome unknown'):
                self.ui.invoke_cached('temp')
        self.assertEqual(replace.call_count, 1)

    def test_cached_bad_response_fails_closed(self):
        self.ui.check = Mock()
        self.ui.counter = 0
        self.ui.directory = MagicMock()
        (self.ui.directory / 'response-1').read_text.return_value = 'partial'
        with patch.object(module.os, 'replace'), self.assertRaisesRegex(module.AdapterError, 'invalid cached UI response'):
            self.ui.invoke_cached('temp')

    def test_cached_diagnostic_response_is_accepted(self):
        self.ui.check = Mock()
        self.ui.counter = 0
        self.ui.directory = MagicMock()
        (self.ui.directory / 'response-1').read_text.return_value = (
            'result=50 rebuilt=1 nodes=101 reason=8\n')
        with patch.object(module.os, 'replace'):
            self.assertEqual(self.ui.invoke_cached('probe-temp')[0], 50)

    def test_cached_state_preserves_flags(self):
        self.ui.check = Mock()
        self.ui.counter = 0
        self.ui.directory = MagicMock()
        (self.ui.directory / 'response-1').read_text.return_value = (
            'result=0 rebuilt=0 nodes=0 reason=0 state=192\n')
        with patch.object(module.os, 'replace'):
            self.assertEqual(self.ui.invoke_cached('state')[4], 192)

    def test_combined_clean_scan_only_used_with_input_gate(self):
        self.ui.check = Mock()
        self.ui.probe = Mock(return_value=True)
        self.ui.clean_scan = True
        self.ui.input_locked = lambda: True
        self.assertTrue(self.ui.page_is_clean())
        self.ui.probe.assert_not_called()
        self.assertIsNone(self.ui.clean_scan)
        self.ui.clean_scan = True
        self.ui.input_locked = lambda: False
        self.assertFalse(self.ui.page_is_clean())
        self.ui.probe.assert_called_once_with('save')

    def test_combined_scan_rejects_pending_changes(self):
        self.ui.check = Mock()
        self.ui.probe = Mock()
        self.ui.clean_scan = False
        self.ui.input_locked = lambda: True
        self.assertFalse(self.ui.page_is_clean())
        self.ui.probe.assert_not_called()

    def test_other_action_invalidates_combined_scan(self):
        self.ui.check = Mock()
        self.ui.clean_scan = True
        self.ui.input_locked = lambda: True
        self.ui.invoke_fresh = Mock(return_value=(20, 0, 0, 0, 0))
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        self.ui.invoke('probe-picker', '123')
        self.assertIsNone(self.ui.clean_scan)
        self.ui.probe = Mock(return_value=True)
        self.assertFalse(self.ui.page_is_clean())
        self.ui.probe.assert_called_once_with('save')

    def test_combined_scan_parses_clean_and_dirty(self):
        self.ui.check = Mock()
        self.ui.input_locked = lambda: True
        self.ui.counter = 0
        self.ui.directory = MagicMock()
        (self.ui.directory / 'response-1').read_text.side_effect = [
            'result=0 rebuilt=1 nodes=99 reason=0 state=0 clean=1\n',
            'result=0 rebuilt=1 nodes=107 reason=0 state=0 clean=0\n']
        with patch.object(module.os, 'replace'):
            self.ui.invoke_cached('probe-temp')
            self.assertIs(self.ui.clean_scan, True)
            self.ui.invoke_cached('probe-temp')
            self.assertIs(self.ui.clean_scan, False)

    def test_account_cache_miss_falls_back_before_input(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=True)
        self.ui.invoke_cached = Mock(return_value=(50, 0, 0, 0, 0))
        self.ui.invoke_fresh = Mock(return_value=(0, 0, 0, 0, 0))
        self.ui.close = Mock()
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        self.assertEqual(self.ui.invoke('account', '123')[0], 0)
        self.ui.invoke_fresh.assert_called_once_with('account', '123')

    def test_account_uncertain_click_is_not_retried(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=True)
        self.ui.invoke_cached = Mock(side_effect=module.AdapterError('outcome unknown'))
        self.ui.invoke_fresh = Mock()
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        with self.assertRaises(module.AdapterError):
            self.ui.invoke('account', '123')
        self.ui.invoke_fresh.assert_not_called()

    def test_prompt_cache_miss_falls_back_without_input(self):
        for action in ('trial', 'license'):
            with self.subTest(action=action):
                self.ui.check = Mock()
                self.ui.start_session = Mock(return_value=True)
                self.ui.invoke_cached = Mock(return_value=(50, 0, 0, 0, 0))
                self.ui.invoke_fresh = Mock(return_value=(0, 0, 0, 0, 0))
                self.ui.close = Mock()
                self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
                self.assertEqual(self.ui.invoke(action, '123')[0], 0)
                self.ui.invoke_fresh.assert_called_once_with(action, '123')

    def test_uncertain_prompt_action_is_not_retried(self):
        for action in ('trial', 'license'):
            with self.subTest(action=action):
                self.ui.check = Mock()
                self.ui.start_session = Mock(return_value=True)
                self.ui.invoke_cached = Mock(side_effect=module.AdapterError('outcome unknown'))
                self.ui.invoke_fresh = Mock()
                self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
                with self.assertRaises(module.AdapterError):
                    self.ui.invoke(action, '123')
                self.ui.invoke_fresh.assert_not_called()

    def test_closing_a_starting_session_signals_worker(self):
        self.ui.session_launched = True
        self.ui.session_started = False
        self.ui.session_unavailable = False
        self.ui.directory = MagicMock()
        self.ui.close()
        (self.ui.directory / 'quit').touch.assert_called_once_with(exist_ok=True)

    def test_cached_validation_failure_uses_fresh_search(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=True)
        self.ui.invoke_cached = Mock(return_value=(50, 0, 0, 0, 0))
        self.ui.invoke_fresh = Mock(return_value=(0, 0, 0, 0, 0))
        self.ui.close = Mock()
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        self.assertEqual(self.ui.invoke('temp', '123')[0], 0)
        self.ui.invoke_fresh.assert_called_once_with('temp', '123')
        self.ui.close.assert_called_once_with()
        self.assertTrue(self.ui.session_unavailable)

    def test_cached_timeout_does_not_fall_back_and_double_click(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=True)
        self.ui.invoke_cached = Mock(side_effect=module.AdapterError('outcome unknown'))
        self.ui.invoke_fresh = Mock()
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        with self.assertRaises(module.AdapterError):
            self.ui.invoke('temp', '123')
        self.ui.invoke_fresh.assert_not_called()

    def test_save_falls_back_when_session_unavailable(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=False)
        self.ui.invoke_fresh = Mock(return_value=(0, 0, 0, 0, 0))
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        self.assertEqual(self.ui.invoke('save', '123')[0], 0)
        self.ui.start_session.assert_called_once()
        self.ui.invoke_fresh.assert_called_once_with('save', '123')

    def test_save_cache_miss_falls_back_to_fresh_search(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=True)
        self.ui.invoke_cached = Mock(return_value=(50, 0, 0, 0, 0))
        self.ui.invoke_fresh = Mock(return_value=(0, 0, 0, 0, 0))
        self.ui.close = Mock()
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        self.assertEqual(self.ui.invoke('save', '123')[0], 0)
        self.ui.invoke_fresh.assert_called_once_with('save', '123')
        self.assertTrue(self.ui.session_unavailable)

    def test_uncertain_cached_save_never_retries_click(self):
        self.ui.check = Mock()
        self.ui.start_session = Mock(return_value=True)
        self.ui.invoke_cached = Mock(side_effect=module.AdapterError('outcome unknown'))
        self.ui.invoke_fresh = Mock()
        self.ui.invoke = module.WineUI.invoke.__get__(self.ui)
        with self.assertRaises(module.AdapterError):
            self.ui.invoke('save', '123')
        self.ui.invoke_fresh.assert_not_called()

    def test_try_action_retries_only_when_control_absent(self):
        self.ui.invoke.return_value = (20, 0, 0, 0, 0)
        self.assertFalse(self.ui.try_action('settings'))
        self.ui.invoke.return_value = (21, 0, 0, 0, 0)
        with self.assertRaises(module.AdapterError): self.ui.try_action('settings')

    def test_unsupported_picker_path_does_not_click(self):
        self.assertFalse(self.ui.select_directory('DVDFabTmpDir', 'E:/Other'))
        self.ui.invoke.assert_not_called()

    def test_save_clicks_once_and_waits_for_pending_changes_to_clear(self):
        self.ui.wait = lambda predicate: predicate()
        self.ui.try_action = Mock(return_value=True)
        self.ui.probe = Mock(return_value=False)
        self.assertTrue(self.ui.save_changes())
        self.ui.try_action.assert_called_once_with('save')
        self.ui.probe.assert_called_once_with('save')

    def test_checkbox_is_clicked_once_without_a_redundant_probe(self):
        self.ui.action = Mock()
        self.assertTrue(self.ui.toggle_folder_opening())
        self.ui.action.assert_called_once_with('disable-folder')
        self.ui.invoke.assert_not_called()

    def test_optional_news_is_closed_only_if_present(self):
        self.ui.wait = lambda predicate: predicate()
        self.ui.try_action = Mock(return_value=False)
        self.ui.probe = Mock()
        self.assertTrue(self.ui.dismiss_optional_news())
        self.ui.probe.assert_not_called()
        self.ui.try_action.return_value = True
        self.ui.probe.return_value = False
        self.assertTrue(self.ui.dismiss_optional_news())
        self.ui.probe.assert_called_once_with('news')

    def test_news_is_checked_before_opening_account(self):
        self.ui.timeout = 90
        self.ui.check = Mock()
        self.ui.invoke.side_effect = [(0, 123, 1, 0, 0), (0, 0, 0, 7, 0)]
        self.ui.wait = lambda predicate: predicate()
        self.ui.state = Mock(return_value=128 | 64)
        self.ui.progress = Mock()
        self.ui.dismiss_optional_news = Mock(return_value=True)
        self.ui.action = Mock()
        self.ui.try_action = Mock(return_value=True)
        self.ui.probe = Mock(return_value=True)
        self.assertTrue(self.ui.open_storage())
        self.ui.dismiss_optional_news.assert_called_once_with()
        self.ui.action.assert_called_once_with('account')
        self.assertEqual([call.args[0] for call in self.ui.progress.call_args_list], [3, 4, 5])

    def test_navigation_deadline_restarts_after_verified_progress(self):
        self.ui.timeout = 90
        self.ui.cancelled = lambda: False
        self.ui.check = Mock()
        self.ui.invoke.side_effect = [(0, 123, 1, 0, 0), (0, 0, 0, 7, 0)]
        self.ui.wait = lambda predicate: predicate()
        state = {'step': 0}
        self.ui.state = lambda: 1 if state['step'] == 0 else 128 | 16
        def probe(name):
            if name == 'ready' and state['step'] >= 1: return True
            if name == 'trial' and state['step'] == 0: return True
            if name == 'storage' and state['step'] == 1: return True
            if name == 'temp' and state['step'] == 2: return True
            return False
        def action(name):
            if name == 'trial': state['step'] = 1
            elif name == 'storage': state['step'] = 2
        self.ui.probe = probe
        self.ui.action = action
        with patch.object(module.time, 'monotonic', side_effect=[0, 0, 0, 100, 100]):
            self.assertTrue(self.ui.open_storage())
        self.assertEqual(state['step'], 2)

    def test_first_run_prompt_takes_priority_over_visible_main(self):
        self.ui.timeout = 90
        self.ui.cancelled = lambda: False
        self.ui.check = Mock()
        self.ui.invoke.side_effect = [(0, 123, 1, 0, 0), (0, 0, 0, 7, 0)]
        self.ui.wait = lambda predicate: predicate()
        self.ui.state = Mock(side_effect=[128 | 32 | 1, 128 | 8])
        self.ui.probe = Mock(return_value=False)
        self.ui.action = Mock()
        self.assertTrue(self.ui.open_storage())
        self.ui.action.assert_called_once_with('trial')


if __name__ == '__main__': unittest.main()
