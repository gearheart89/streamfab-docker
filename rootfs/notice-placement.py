"""Coordinate temporary non-overlap between setup notices and UI controls."""
import json
import math
import os
from pathlib import Path
import time

AVOID = Path('/tmp/streamfab-notice-avoid.json')


def overlaps(a, b):
    return a[0] < b[2] and a[2] > b[0] and a[1] < b[3] and a[3] > b[1]


def read_avoid(path=AVOID):
    try:
        value = json.loads(path.read_text(encoding='ascii'))
        pid = value['pid']
        deadline = value['deadline']
        rect = value['rect']
        if (not isinstance(pid, int) or pid <= 0 or not isinstance(deadline, (int, float)) or
                not math.isfinite(deadline) or deadline <= time.monotonic() or
                not isinstance(rect, list) or len(rect) != 4 or
                any(not isinstance(v, int) for v in rect) or rect[0] >= rect[2] or rect[1] >= rect[3]):
            return None
        os.kill(pid, 0)
        return tuple(rect)
    except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError):
        return None


def position(screen_width, screen_height, width, height, avoid=None):
    right = max(0, screen_width - width - 24)
    default = (right, 36)
    if not avoid or not overlaps((right, 36, right + width, 36 + height), avoid):
        return default
    candidates = [(right, avoid[3] + 12), (right, avoid[1] - height - 12),
                  (avoid[0] - width - 12, 36), (avoid[2] + 12, 36)]
    for x, y in candidates:
        if (x >= 0 and y >= 0 and x + width <= screen_width and y + height <= screen_height and
                not overlaps((x, y, x + width, y + height), avoid)):
            return x, y
    return default  # The caller's independent overlap guard will stop safely.
