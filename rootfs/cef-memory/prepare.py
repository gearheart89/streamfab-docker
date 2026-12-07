#!/usr/bin/env python3
"""Prepare a private cache for a compatible StreamFab libcef executable section.

Print the source identity and mapping parameters. Unsupported layouts fail closed.
This is an experimental helper, not a general Wine image cache.
"""
import argparse
import fcntl
import hashlib
import os
from pathlib import Path
import stat
import struct
import sys
import tempfile

def section_layout(f, size):
    """Accept the non-writable AMD64 PE layout supported by the Wine hook."""
    def read_at(offset, length):
        if offset < 0 or length < 0 or offset + length > size:
            raise ValueError('truncated PE image')
        f.seek(offset)
        data = f.read(length)
        if len(data) != length:
            raise ValueError('truncated PE image')
        return data

    dos = read_at(0, 64)
    if dos[:2] != b'MZ':
        raise ValueError('unsupported browser library')
    pe = struct.unpack_from('<I', dos, 60)[0]
    header = read_at(pe, 24)
    if header[:4] != b'PE\0\0':
        raise ValueError('unsupported PE signature')
    machine, count, _, _, _, opt_size, flags = struct.unpack_from('<HHIIIHH', header, 4)
    if machine != 0x8664 or not flags & 0x2000 or not 1 <= count <= 96 or opt_size < 64:
        raise ValueError('unsupported PE image')
    opt = read_at(pe + 24, opt_size)
    if struct.unpack_from('<H', opt)[0] != 0x20b or struct.unpack_from('<I', opt, 32)[0] != 4096:
        raise ValueError('unsupported PE alignment')
    sections = read_at(pe + 24 + opt_size, count * 40)
    matches = []
    for i in range(count):
        entry = sections[i * 40:(i + 1) * 40]
        if entry[:8].split(b'\0', 1)[0] != b'.text':
            continue
        virtual, rva, raw, offset = struct.unpack_from('<IIII', entry, 8)
        attributes = struct.unpack_from('<I', entry, 36)[0]
        mapped = (virtual + 4095) & ~4095
        if (not virtual or not raw or raw % 512 or offset % 512 or not offset % 4096 or
            rva % 4096 or raw > mapped or ((raw + 4095) & ~4095) != mapped or offset + raw > size or
            attributes & 0xe0000000 != 0x60000000 or mapped > 1024 * 1024 * 1024):
            raise ValueError('unsupported executable section layout')
        matches.append((offset, raw, mapped))
    if len(matches) != 1:
        raise ValueError('ambiguous executable section')
    return matches[0]

def identity(st):
    return (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)

def private_dir(path):
    os.makedirs(path, mode=0o700, exist_ok=True)
    st = os.lstat(path)
    if not stat.S_ISDIR(st.st_mode) or st.st_uid != os.geteuid() or st.st_mode & 0o077:
        raise ValueError('cache directory must be owned by the application user and private')

def cache_valid(path, raw_size, map_size, section_hash):
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW)
        with os.fdopen(fd, 'rb') as f:
            st = os.fstat(f.fileno())
            if not stat.S_ISREG(st.st_mode) or st.st_uid != os.geteuid() or st.st_size != map_size or st.st_mode & 0o077:
                return False
            h = hashlib.sha256()
            remaining = raw_size
            while remaining:
                data = f.read(min(1024 * 1024, remaining))
                if not data: return False
                h.update(data)
                remaining -= len(data)
            return h.hexdigest() == section_hash and f.read() == bytes(map_size - raw_size)
    except OSError:
        return False

def prepare(source, directory):
    private_dir(directory)
    lockfd = os.open(os.path.join(directory, 'prepare.lock'), os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600)
    with os.fdopen(lockfd, 'r+b') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        fd = os.open(source, os.O_RDONLY | os.O_NOFOLLOW)
        with os.fdopen(fd, 'rb') as f:
            before = os.fstat(f.fileno())
            if not stat.S_ISREG(before.st_mode):
                raise ValueError('unsupported browser library')
            offset, raw_size, map_size = section_layout(f, before.st_size)
            f.seek(offset)
            h = hashlib.sha256()
            remaining = raw_size
            while remaining:
                data = f.read(min(1024 * 1024, remaining))
                if not data: raise ValueError('truncated browser library')
                h.update(data)
                remaining -= len(data)
            section_hash = h.hexdigest()
            if identity(before) != identity(os.fstat(f.fileno())):
                raise ValueError('browser library changed during validation')
            cache = os.path.join(directory, 'cef-text')
            if not cache_valid(cache, raw_size, map_size, section_hash):
                tempfd, tmp = tempfile.mkstemp(prefix='.cef-text-', dir=directory)
                try:
                    with os.fdopen(tempfd, 'wb') as out:
                        f.seek(offset)
                        left = raw_size
                        section = hashlib.sha256()
                        while left:
                            data = f.read(min(1024 * 1024, left))
                            if not data: raise ValueError('truncated browser library')
                            out.write(data)
                            section.update(data)
                            left -= len(data)
                        out.write(bytes(map_size - raw_size))
                        out.flush()
                        os.fsync(out.fileno())
                    if section.hexdigest() != section_hash or identity(before) != identity(os.fstat(f.fileno())):
                        raise ValueError('browser library changed while building cache')
                    os.replace(tmp, cache)
                finally:
                    if os.path.exists(tmp): os.unlink(tmp)
            if identity(before) != identity(os.stat(source, follow_symlinks=False)):
                raise ValueError('browser library was replaced during preparation')
            cached = os.stat(cache, follow_symlinks=False)
            return ':'.join(str(v) for v in identity(before) + identity(cached) + (offset, map_size))

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('source', type=Path)
    parser.add_argument('cache_dir', type=Path)
    args = parser.parse_args()
    try:
        print(prepare(args.source, args.cache_dir))
    except (OSError, ValueError) as exc:
        print(f'CEF sharing disabled: {exc}', file=sys.stderr)
        sys.exit(1)
