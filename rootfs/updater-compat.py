#!/usr/bin/python3
"""Reversible compatibility patch for one positively identified updater build.

LiveUpdate's UI timer inserts a null map value before worker initialization.
Remove only the unused inserting lookup; leave update/check/install code intact.
Unknown vendor builds are deliberately untouched. No vendor bytes are shipped.
"""
import argparse
import hashlib
import os
from pathlib import Path
import stat
import struct
import tempfile

ORIGINAL = '3194ea8b469c301c200e3492fc0e245edef1362d33f804cc4751a085b719a66c'
PATCHED = '86860c86ee342058dae71921a9dd27e1af99dc970fb21f3c74a888376405284c'
CALL_RVA = 0x8341b
CALL = bytes.fromhex('e8 c0 5b fe ff')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def patch_bytes(data):
    if digest(data) != ORIGINAL:
        raise ValueError('Unrecognized updater bytes')
    result = bytearray(data)
    pe = struct.unpack_from('<I', result, 0x3c)[0]
    count = struct.unpack_from('<H', result, pe+6)[0]
    table = pe+24+struct.unpack_from('<H', result, pe+20)[0]
    for index in range(count):
        _, size, rva, raw_size, raw = struct.unpack_from('<8sIIII', result, table+40*index)
        if rva <= CALL_RVA < rva+min(size, raw_size):
            offset = raw+CALL_RVA-rva
            break
    else:
        raise ValueError('Instruction outside file-backed sections')
    if result[offset:offset+5] != CALL:
        raise ValueError('Unexpected instruction')
    result[offset:offset+5] = b'\x90'*5
    if digest(result) != PATCHED:
        raise ValueError('Unexpected patched hash')
    return bytes(result)


def updater_running():
    for entry in Path('/proc').iterdir():
        if entry.name.isdigit():
            try:
                if (entry/'comm').read_text().strip().lower().startswith('streamupdate'):
                    return True
            except (FileNotFoundError, PermissionError, ProcessLookupError):
                pass
    return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('application_directory', type=Path)
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument('--restore', action='store_true',
                           help='restore the backup and persistently disable automatic patching')
    selection.add_argument('--enable', action='store_true',
                           help='clear the persistent opt-out and apply the known fix')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    target = args.application_directory/'StreamUpdate.exe'
    if not target.is_file():
        print('Updater compatibility: no updater installed.')
        return 0
    original = target.read_bytes()
    current = digest(original)
    prefix = Path(os.environ.get('WINEPREFIX', '/config/wine'))
    backup = prefix/'.streamfab-compat'/(ORIGINAL+'.exe')
    disabled = backup.parent/'updater-map-fix.disabled'
    if args.check:
        print('Updater compatibility: ' + {ORIGINAL: 'known unpatched build',
              PATCHED: 'known corrected build'}.get(current, 'unrecognized build; untouched'))
        return 0
    if args.enable or (not args.restore and os.environ.get('STREAMFAB_UPDATER_MAP_FIX') == 'true'):
        disabled.unlink(missing_ok=True)
    restore = args.restore or (not args.enable and os.environ.get('STREAMFAB_UPDATER_MAP_FIX') != 'true')
    if not restore and disabled.exists():
        print('Updater compatibility: automatic patch disabled.')
        return 0
    if current == (ORIGINAL if restore else PATCHED):
        if args.restore:
            disabled.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
            disabled.touch(mode=0o600)
        print('Updater compatibility: already ' + ('original.' if restore else 'corrected.'))
        return 0
    if current != (PATCHED if restore else ORIGINAL):
        print('Updater compatibility: unrecognized build; untouched.')
        return 0
    if updater_running():
        print('Updater compatibility: updater running; no files changed.')
        return 1
    if restore:
        replacement = backup.read_bytes()
        if digest(replacement) != ORIGINAL:
            raise ValueError('Original backup hash does not match')
    else:
        replacement = patch_bytes(original)
        backup.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
        if backup.exists():
            if digest(backup.read_bytes()) != ORIGINAL:
                raise ValueError('Existing backup hash does not match')
        else:
            with backup.open('xb') as output:
                output.write(original)
                output.flush()
                os.fsync(output.fileno())
            backup.chmod(0o600)
    mode = stat.S_IMODE(target.stat().st_mode)
    descriptor, temporary = tempfile.mkstemp(prefix='.streamupdate-compat-', dir=target.parent)
    try:
        with os.fdopen(descriptor, 'wb') as output:
            output.write(replacement)
            output.flush()
            os.fsync(output.fileno())
        os.chmod(temporary, mode)
        if updater_running() or target.read_bytes() != original:
            raise RuntimeError('Updater state changed; refusing replacement')
        os.replace(temporary, target)
        if args.restore:
            disabled.touch(mode=0o600)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)
    print('Updater compatibility: ' + ('original restored.' if restore else
          'known timer/map race corrected; original backed up.'))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
