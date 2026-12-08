"""Recognize a unique three-bar menu glyph in verified title-bar button crops.

The caller must independently validate the live window, process, input lock,
button rectangles and post-click popup. An ambiguous shape is not a match.
"""
from statistics import median


def is_menu_glyph(pixels, width, height):
    if not (12 <= width <= 48 and 12 <= height <= 48) or len(pixels) != width * height:
        return False
    border = [pixels[y * width + x] for y in range(height) for x in range(width)
              if x < 2 or x >= width - 2 or y < 2 or y >= height - 2]
    background = median(border)
    minimum = max(4, int(width * 0.25))
    rows = []
    for y in range(2, height - 2):
        runs = []
        start = None
        for x in range(2, width - 1):
            foreground = x < width - 2 and abs(pixels[y * width + x] - background) >= 40
            if foreground and start is None:
                start = x
            elif not foreground and start is not None:
                runs.append((start, x))
                start = None
        longest = max(runs, key=lambda r: r[1] - r[0], default=(0, 0))
        if longest[1] - longest[0] >= minimum:
            rows.append((y, longest[0], longest[1]))
    bands = []
    for row in rows:
        if not bands or row[0] != bands[-1][-1][0] + 1:
            bands.append([])
        bands[-1].append(row)
    if len(bands) != 3 or any(len(band) > max(3, height // 5) for band in bands):
        return False
    centers = [median((r[1] + r[2]) / 2 for r in band) for band in bands]
    lengths = [median(r[2] - r[1] for r in band) for band in bands]
    gaps = [bands[i + 1][0][0] - bands[i][-1][0] for i in range(2)]
    return (max(centers) - min(centers) <= width * .2 and
            min(lengths) >= max(lengths) * .5 and
            min(gaps) >= 2 and max(gaps) <= min(gaps) * 2 + 1)


def unique_menu_glyph(crops):
    matches = [index for index, (pixels, width, height) in enumerate(crops)
               if is_menu_glyph(pixels, width, height)]
    return matches[0] if len(matches) == 1 else None
