import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('menu_icon', Path('rootfs/storage-v6-menu-icon.py'))
icon = importlib.util.module_from_spec(spec)
spec.loader.exec_module(icon)

def crop(rows):
    assert len(rows) == 20 and all(len(row) == 20 for row in rows)
    return ([119 if c == '#' else 239 for row in rows for c in row], 20, 20)

EMPTY = '....................'
CLOSE = crop([EMPTY]*5 + ['.....##......##.....', '.....###....###.....',
    '......###..###......', '.......######.......', '........####........',
    '........####........', '.......######.......', '......###..###......',
    '.....###....###.....', '.....##......##.....'] + [EMPTY]*5)
MAXIMIZE = crop([EMPTY]*5 + ['....############....']*3 + ['....#..........#....']*6 +
                ['....############....'] + [EMPTY]*5)
MINIMIZE = crop([EMPTY]*9 + ['.....##########.....']*2 + [EMPTY]*9)
MENU = crop([EMPTY]*5 + ['....############....']*2 + [EMPTY]*2 +
            ['....############....']*2 + [EMPTY]*2 + ['....#######.####....']*2 + [EMPTY]*5)
THEME = crop([EMPTY]*5 + ['......##....##......', '.....##########.....',
             '....############....', '....###########.....', '......########......',
             '......#######.......', '......#######.......', '......#######.......',
             '......#######.......', '.......######.......'] + [EMPTY]*5)


class MenuIconTests(unittest.TestCase):
    def test_observed_titlebar_has_one_menu_icon(self):
        self.assertEqual(icon.unique_menu_glyph([CLOSE, MAXIMIZE, MINIMIZE, MENU, THEME]), 3)

    def test_reordered_buttons_are_not_tied_to_a_position(self):
        self.assertEqual(icon.unique_menu_glyph([THEME, MENU, CLOSE, MAXIMIZE, MINIMIZE]), 1)

    def test_dark_background_and_larger_display_scale(self):
        pixels, width, height = MENU
        inverted = ([255 - p for p in pixels], width, height)
        self.assertTrue(icon.is_menu_glyph(*inverted))
        scaled = [pixels[(y // 2) * width + (x // 2)] for y in range(40) for x in range(40)]
        self.assertTrue(icon.is_menu_glyph(scaled, 40, 40))

    def test_ambiguous_or_missing_icon_fails_closed(self):
        self.assertIsNone(icon.unique_menu_glyph([MENU, MENU]))
        self.assertIsNone(icon.unique_menu_glyph([CLOSE, MAXIMIZE, MINIMIZE, THEME]))


if __name__ == '__main__':
    unittest.main()
