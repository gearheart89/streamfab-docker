"""Find one unambiguous Settings word in OCR TSV from an isolated popup crop.

The caller must separately verify the live popup's process, ownership, geometry,
input lock, and freshness immediately before any click.
"""
import csv
import io
import math


def settings_match(tsv, width, height, min_confidence=80):
    if width <= 0 or height <= 0:
        return None
    matches = []
    try:
        for row in csv.DictReader(io.StringIO(tsv), delimiter='\t'):
            if (row.get('text') or '').strip().casefold() != 'settings':
                continue
            confidence = float(row['conf'])
            x, y, w, h = (int(row[k]) for k in ('left', 'top', 'width', 'height'))
            if not math.isfinite(confidence) or confidence < min_confidence or x < 0 or y < 0 or w <= 0 or h <= 0 or x + w > width or y + h > height:
                return None
            matches.append((x, y, w, h))
    except (TypeError, ValueError, KeyError, csv.Error):
        return None
    return matches[0] if len(matches) == 1 else None
