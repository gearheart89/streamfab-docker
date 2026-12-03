#!/usr/bin/env python3
"""Prepare a private cache for the single tested StreamFab libcef build.

Print the source identity on success. Unknown or changing files fail closed.
This is an experimental helper, not a general Wine image cache.
"""
import argparse
import fcntl
import hashlib
import os
from pathlib import Path
import stat
import sys
import tempfile

DLL_HASH = '69cd83bdbbfc34e4cb0bbd955b3f6fbdcae71f0b781b0cd1a3fc43b108cfbf63'
SECTION_HASH = 'edc46bfc3ffc8f48595313baa6dbe46cca27be41304072d4f1909028babc319d'
OFFSET = 1536
RAW_SIZE = 246678528
MAP_SIZE = 246681600

def identity(st):
    return (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)

def private_dir(path):
    os.makedirs(path, mode=0o700, exist_ok=True)
    st = os.lstat(path)
    if not stat.S_ISDIR(st.st_mode) or st.st_uid != os.geteuid() or st.st_mode & 0o077:
        raise ValueError('cache directory must be owned by the application user and private')

def cache_valid(path):
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW)
        with os.fdopen(fd, 'rb') as f:
            st = os.fstat(f.fileno())
            if not stat.S_ISREG(st.st_mode) or st.st_uid != os.geteuid() or st.st_size != MAP_SIZE or st.st_mode & 0o077:
                return False
            h = hashlib.sha256()
            remaining = RAW_SIZE
            while remaining:
                data = f.read(min(1024 * 1024, remaining))
                if not data: return False
                h.update(data)
                remaining -= len(data)
            return h.hexdigest() == SECTION_HASH and f.read() == bytes(MAP_SIZE - RAW_SIZE)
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
            if not stat.S_ISREG(before.st_mode) or hashlib.file_digest(f, 'sha256').hexdigest() != DLL_HASH:
                raise ValueError('unsupported browser library')
            if identity(before) != identity(os.fstat(f.fileno())):
                raise ValueError('browser library changed during validation')
            cache = os.path.join(directory, 'cef-text')
            if not cache_valid(cache):
                tempfd, tmp = tempfile.mkstemp(prefix='.cef-text-', dir=directory)
                try:
                    with os.fdopen(tempfd, 'wb') as out:
                        f.seek(OFFSET)
                        left = RAW_SIZE
                        section = hashlib.sha256()
                        while left:
                            data = f.read(min(1024 * 1024, left))
                            if not data: raise ValueError('truncated browser library')
                            out.write(data)
                            section.update(data)
                            left -= len(data)
                        out.write(bytes(MAP_SIZE - RAW_SIZE))
                        out.flush()
                        os.fsync(out.fileno())
                    if section.hexdigest() != SECTION_HASH or identity(before) != identity(os.fstat(f.fileno())):
                        raise ValueError('browser library changed while building cache')
                    os.replace(tmp, cache)
                finally:
                    if os.path.exists(tmp): os.unlink(tmp)
            if identity(before) != identity(os.stat(source, follow_symlinks=False)):
                raise ValueError('browser library was replaced during preparation')
            cached = os.stat(cache, follow_symlinks=False)
            return ':'.join(str(v) for v in identity(before) + identity(cached))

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
