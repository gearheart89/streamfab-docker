"""Version 6 first-install storage flow, independent of the version 7 flow.

The adapter owns window, process, input-lock and control validation. This module
never clicks directly and requires independently verified saved settings.
"""
import ntpath


class SetupError(Exception):
    pass


def normalize(value, drive):
    if not isinstance(value, str) or '\x00' in value:
        return None
    value = value.strip().replace('/', '\\')
    letter, tail = ntpath.splitdrive(value)
    if letter.casefold() != (drive + ':').casefold() or not tail.startswith('\\'):
        return None
    if any(part == '..' for part in tail.split('\\')):
        return None
    value = ntpath.normcase(ntpath.normpath(value))
    return None if value == ntpath.normcase(drive + ':\\') else value


def run(ui, settings, *, first_install, cancelled=None, progress=None):
    """Configure the verified version 6 dialog and check its saved values.

    `open_storage` must establish a newly opened version 6 dialog while viewer
    input is locked; it must not reuse a dialog containing the user's edits.
    `save_changes` succeeds only after the owned dialog actually closes.
    """
    def check():
        if cancelled is not None and cancelled():
            raise SetupError('setup canceled')

    def step(number):
        if progress is not None:
            progress(number)

    def valid_paths(values):
        return (normalize(values.get('DVDFabTmpDir', ''), 'E') == normalize('E:/StreamFab', 'E') and
                normalize(values.get('DRMDownloaderOutputPath', ''), 'D') == normalize('D:/Downloads', 'D'))

    check()
    if not first_install:
        raise SetupError('not an eligible first installation')
    step(1)
    if not ui.prepare_destinations('D:/Downloads', 'E:/StreamFab'):
        raise SetupError('destination unavailable')
    check()
    step(2)
    if not ui.open_storage():
        raise SetupError('settings unavailable')
    # The watcher docks Wine's real tray without moving the settings window.
    # Like the version 7 path, an unavailable watcher must not corrupt setup.
    ui.start_tray_watch()
    check()
    before = settings.read()
    if before is None:
        raise SetupError('saved settings unavailable')
    option = before.get('OpenFolderAfterFinish', '').strip().casefold()
    if option not in ('', 'true', 'false'):
        raise SetupError('folder-opening setting is unknown')
    for key, drive, wanted, default in (
        ('DVDFabTmpDir', 'E', 'E:/StreamFab', 'C:/users/app/Documents/DVDFab/StreamFab/Temp'),
        ('DRMDownloaderOutputPath', 'D', 'D:/Downloads', 'C:/users/app/Documents/DVDFab/StreamFab/Output'),
    ):
        value = before.get(key, '')
        if normalize(value, drive) != normalize(wanted, drive) and normalize(value, 'C') != normalize(default, 'C'):
            raise SetupError(key + ' is not a recognized fresh-install default')

    changes = False
    for number, key, drive, desired in (
        (7, 'DVDFabTmpDir', 'E', 'E:/StreamFab'),
        (8, 'DRMDownloaderOutputPath', 'D', 'D:/Downloads'),
    ):
        check()
        if normalize(before.get(key, ''), drive) != normalize(desired, drive):
            step(number)
            if not ui.select_directory(key, desired):
                raise SetupError(key + ' selection not verified')
            changes = True
    if option in ('', 'true'):
        check()
        step(9)
        if not ui.toggle_folder_opening():
            raise SetupError('folder-opening control unavailable')
        changes = True
    if changes:
        check()
        step(10)
        if not ui.save_changes():
            raise SetupError('settings save not verified')
        before = ui.wait_for_saved(settings, lambda v: valid_paths(v) and
                                   v.get('OpenFolderAfterFinish', '').strip().casefold() in ('true', 'false'))
        if before is None:
            raise SetupError('saved settings unavailable after folder save')
    elif not ui.discard_unchanged_settings():
        raise SetupError('unchanged settings dialog could not be closed')

    if not valid_paths(before):
        raise SetupError('saved folder verification failed')
    option = before.get('OpenFolderAfterFinish', '').strip().casefold()
    if option == 'true':
        check()
        step(11)
        if not ui.open_storage() or not ui.toggle_folder_opening() or not ui.save_changes():
            raise SetupError('folder-opening setting not saved')
    elif option != 'false':
        raise SetupError('folder-opening setting is unknown')
    check()
    step(12)
    after = ui.wait_for_saved(settings, lambda v: valid_paths(v) and
                              v.get('OpenFolderAfterFinish', '').strip().casefold() == 'false')
    if after is None or not valid_paths(after) or after.get('OpenFolderAfterFinish', '').strip().casefold() != 'false':
        raise SetupError('final saved settings verification failed')
    return True
