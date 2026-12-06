"""First-install storage setup orchestration; the UI adapter must verify actions.

The Wine UI adapter supplies guarded actions and saved-state verification.
"""
import importlib.util
from pathlib import Path

_spec = importlib.util.spec_from_file_location(
    'storage_setup_verify', Path(__file__).with_name('storage-setup-verify.py'))
_verify = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_verify)


class SetupError(Exception):
    """A setup action failed or could not be independently verified."""


def run(ui, settings, *, first_install, output='D:/Downloads', temp='E:/StreamFab', cancelled=None, progress=None):
    """Run once through an adapter; all UI operations return verified outcomes.

    The adapter must fail closed on ambiguous windows, pending user edits,
    interruption or timeout. `settings.read()` returns saved values only, never
    unsaved UI state. Returns True only after all required values are verified.
    """
    def check_cancel():
        if cancelled is not None and cancelled():
            raise SetupError('setup canceled')
    def step(number):
        if progress is not None:
            progress(number)

    check_cancel()
    if not first_install:
        raise SetupError('not an eligible first installation')
    wanted_output = _verify.normalize_drive_path(output, 'D')
    wanted_temp = _verify.normalize_drive_path(temp, 'E')
    if not wanted_output or not wanted_temp:
        raise SetupError('invalid destination')
    check_cancel()
    step(1)
    if not ui.prepare_destinations(output, temp):
        raise SetupError('destination unavailable')
    check_cancel()
    step(2)
    if not ui.open_storage():
        raise SetupError('settings unavailable')
    step(6)
    if not ui.page_is_clean():
        raise SetupError('settings contain pending changes')
    before = settings.read()
    if before is None:
        raise SetupError('saved settings unavailable')
    option = before.get('OpenFolderAfterFinish', '').strip().casefold()
    if option not in ('', 'true', 'false'):
        raise SetupError('folder-opening setting is unknown')
    starting_values = before.copy()
    # An absent executable does not prove the prefix has no user data. Only
    # replace the observed fresh-install defaults or the requested values.
    for key, drive, default, desired in (
        ('DVDFabTmpDir', 'E', 'C:/users/app/Documents/DVDFab/StreamFab/Temp', wanted_temp),
        ('DRMDownloaderOutputPath', 'D', 'C:/users/app/Documents/DVDFab/StreamFab/Output', wanted_output),
    ):
        value = before.get(key, '')
        current = _verify.normalize_drive_path(value, drive)
        default_path = _verify.normalize_drive_path(value, 'C')
        expected_default = _verify.normalize_drive_path(default, 'C')
        if current != desired and default_path != expected_default:
            raise SetupError(key + ' is not a recognized fresh-install default')
    changes = False
    for key, drive, desired, value in (
        ('DVDFabTmpDir', 'E', wanted_temp, temp),
        ('DRMDownloaderOutputPath', 'D', wanted_output, output),
    ):
        current = _verify.normalize_drive_path(before.get(key, ''), drive)
        if current != desired:
            check_cancel()
            step(7 if key == 'DVDFabTmpDir' else 8)
            if not ui.select_directory(key, value):
                raise SetupError(key + ' selection not verified')
            changes = True
    # On a fresh profile an absent key has been observed with the box checked.
    # The provisional toggle is verified after saving and corrected at most
    # once if the application persisted true instead.
    if option in ('', 'true'):
        check_cancel()
        step(9)
        if not ui.toggle_folder_opening():
            raise SetupError('folder-opening control unavailable')
        changes = True
    if changes:
        check_cancel()
        step(10)
        if not ui.save_changes():
            raise SetupError('settings save not verified')
        before = ui.wait_for_saved(settings, lambda values:
            _verify.normalize_drive_path(values.get('DVDFabTmpDir', ''), 'E') == wanted_temp and
            _verify.normalize_drive_path(values.get('DRMDownloaderOutputPath', ''), 'D') == wanted_output and
            values.get('OpenFolderAfterFinish', '').strip().casefold() in ('true', 'false') and
            any(values.get(key, '') != starting_values.get(key, '') for key in
                ('DVDFabTmpDir', 'DRMDownloaderOutputPath', 'OpenFolderAfterFinish')))
        if before is None:
            raise SetupError('saved settings unavailable after folder save')
    if (_verify.normalize_drive_path(before.get('DVDFabTmpDir', ''), 'E') != wanted_temp or
        _verify.normalize_drive_path(before.get('DRMDownloaderOutputPath', ''), 'D') != wanted_output):
        raise SetupError('saved folder verification failed')

    option = before.get('OpenFolderAfterFinish', '').strip().casefold()
    if option == 'true':
        check_cancel()
        step(11)
        if not ui.page_is_clean() or not ui.toggle_folder_opening():
            raise SetupError('folder-opening setting not saved')
        check_cancel()
        if not ui.save_changes():
            raise SetupError('folder-opening setting not saved')
    elif option != 'false':
        raise SetupError('folder-opening setting is unknown')
    check_cancel()
    step(12)
    after = ui.wait_for_saved(settings, lambda values:
        _verify.normalize_drive_path(values.get('DVDFabTmpDir', ''), 'E') == wanted_temp and
        _verify.normalize_drive_path(values.get('DRMDownloaderOutputPath', ''), 'D') == wanted_output and
        values.get('OpenFolderAfterFinish', '').strip().casefold() == 'false')
    if after is None:
        raise SetupError('final settings unavailable')
    if (_verify.normalize_drive_path(after.get('DVDFabTmpDir', ''), 'E') != wanted_temp or
        _verify.normalize_drive_path(after.get('DRMDownloaderOutputPath', ''), 'D') != wanted_output or
        after.get('OpenFolderAfterFinish', '').strip().casefold() != 'false'):
        raise SetupError('final saved settings verification failed')
    return True
