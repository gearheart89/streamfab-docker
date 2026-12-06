#!/usr/bin/env python3
"""Read-only verification of StreamFab's saved first-install storage choices."""
import argparse
import configparser
import ntpath
import sys
from pathlib import Path


def normalize_drive_path(value, drive):
    """Return a normalized absolute non-root Wine drive path, or None."""
    if not value or '\x00' in value:
        return None
    path = value.strip().replace('/', '\\')
    letter, tail = ntpath.splitdrive(path)
    if letter.casefold() != (drive + ':').casefold() or not tail.startswith('\\'):
        return None
    # Reject traversal even if normalization would bring it back under the drive.
    if any(part == '..' for part in tail.split('\\')):
        return None
    normalized = ntpath.normcase(ntpath.normpath(path))
    if normalized == ntpath.normcase(drive + ':\\'):
        return None
    return normalized


def verify(path, expected_output, expected_temp, *, require_option=True, allow_other_folders=False):
    expected = {
        'DRMDownloaderOutputPath': normalize_drive_path(expected_output, 'D'),
        'DVDFabTmpDir': normalize_drive_path(expected_temp, 'E'),
    }
    if any(value is None for value in expected.values()):
        return False, 'invalid expected path'
    parser = configparser.RawConfigParser(interpolation=None, strict=True)
    try:
        with Path(path).open('r', encoding='utf-8-sig') as source:
            parser.read_file(source)
        for key, drive in (('DRMDownloaderOutputPath', 'D'), ('DVDFabTmpDir', 'E')):
            actual = normalize_drive_path(parser.get('General', key, fallback=''), drive)
            if actual is None or (not allow_other_folders and actual != expected[key]):
                return False, key + ' unverified'
        if require_option and parser.get('General', 'OpenFolderAfterFinish', fallback='').strip().casefold() != 'false':
            return False, 'folder-opening option unverified'
    except (OSError, UnicodeError, configparser.Error):
        return False, 'settings unreadable or ambiguous'
    return True, 'saved storage settings verified'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ini')
    parser.add_argument('--output', required=True)
    parser.add_argument('--temp', required=True)
    args = parser.parse_args()
    ok, reason = verify(args.ini, args.output, args.temp)
    print(reason)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
