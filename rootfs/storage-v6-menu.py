"""Version 6 menu recognition using validated window bounds and in-memory OCR."""
import importlib.util
import subprocess
import time
from pathlib import Path


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, Path(__file__).with_name(path))
    if spec is None or spec.loader is None:
        raise RuntimeError('menu recognition unavailable')
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def capture(rect):
    from Xlib import X, display
    left, top, right, bottom = rect
    d = display.Display()
    try:
        screen = d.screen(); root = screen.root; size = root.get_geometry()
        width, height = right - left, bottom - top
        if (left < 0 or top < 0 or width <= 0 or height <= 0 or right > size.width or
                bottom > size.height or width * height > 4000000):
            raise RuntimeError('menu crop outside desktop')
        formats = [f for f in d.display.info.pixmap_formats if f.depth == screen.root_depth]
        visuals = [v for depth in screen.allowed_depths for v in depth.visuals if v.visual_id == screen.root_visual]
        if (len(formats) != 1 or formats[0].bits_per_pixel != 32 or len(visuals) != 1 or
                (visuals[0].red_mask, visuals[0].green_mask, visuals[0].blue_mask) != (0xff0000, 0xff00, 0xff)):
            raise RuntimeError('unsupported X11 pixel format')
        # Reject visible top-level X windows above the Wine desktop that overlap
        # the crop; Win32 hit testing cannot see an independent X11 overlay.
        children = root.query_tree().children
        # The Wine desktop is a child of an unnamed top-level host. Locate it
        # by the same name used by the nested compositor supervisor, then walk
        # to its root child. Only the compositor's explicitly named overlay is
        # allowed above it; other overlapping windows cause a safe stop.
        pending = [(w, i) for i, w in enumerate(children)]
        desktops = []
        while pending:
            window, top_index = pending.pop()
            try:
                if (window.get_wm_name() or '') == 'StreamFab - Wine Desktop':
                    desktops.append(top_index)
                pending.extend((child, top_index) for child in window.query_tree().children)
            except Exception as exc:
                raise RuntimeError('desktop stacking unavailable') from exc
        if len(desktops) != 1:
            raise RuntimeError('Wine desktop window ambiguous')
        for window in children[desktops[0] + 1:]:
            try:
                attrs = window.get_attributes()
                if attrs.map_state != X.IsViewable:
                    continue
                geo = window.get_geometry()
                if geo.x >= right or geo.y >= bottom or geo.x + geo.width <= left or geo.y + geo.height <= top:
                    continue
                if ((window.get_wm_name() or '') == 'StreamFab Compositor Overlay' and
                        attrs.override_redirect and geo.depth == 32 and geo.x == 0 and geo.y == 0 and
                        geo.width == size.width and geo.height == size.height):
                    continue
                raise RuntimeError('menu crop obscured by another window')
            except RuntimeError:
                raise
            except Exception as exc:
                raise RuntimeError('desktop stacking unavailable') from exc
        image = root.get_image(left, top, width, height, X.ZPixmap, 0xffffffff)
        if image is None or len(image.data) != width * height * 4:
            raise RuntimeError('menu pixels unavailable')
        order = d.display.info.image_byte_order
        if order not in (X.LSBFirst, X.MSBFirst):
            raise RuntimeError('unsupported X11 byte order')
        raw = image.data; rgb = bytearray(width * height * 3)
        for i in range(width * height):
            j = i * 4
            rgb[i*3:i*3+3] = (bytes((raw[j+2], raw[j+1], raw[j])) if order == X.LSBFirst
                               else bytes((raw[j+1], raw[j+2], raw[j+3])))
        return rgb, width, height
    finally:
        d.close()


def menu_glyph(rectangles):
    icon = load('v6_icon', 'storage-v6-menu-icon.py')
    crops = []
    for rect in rectangles:
        pixels, w, h = capture(rect)
        crops.append(([sum(pixels[i:i+3]) // 3 for i in range(0, len(pixels), 3)], w, h))
    index = icon.unique_menu_glyph(crops)
    if index is None:
        raise RuntimeError('version 6 menu icon ambiguous')
    return rectangles[index]


def settings_label(rect, canceled):
    matcher = load('v6_ocr', 'storage-v6-menu-ocr.py')
    last = None
    for _ in range(4):
        if canceled():
            raise RuntimeError('setup canceled')
        time.sleep(.7)
        rgb, width, height = capture(rect)
        scaled = bytearray(width * height * 12)
        for y in range(height):
            row = bytearray(width * 6)
            for x in range(width):
                pixel = rgb[(y*width+x)*3:(y*width+x+1)*3]
                row[x*6:x*6+6] = pixel + pixel
            start = y * width * 12
            scaled[start:start+width*6] = row
            scaled[start+width*6:start+width*12] = row
        result = subprocess.run(['tesseract', 'stdin', 'stdout', '--psm', '11',
                                 '-c', 'tessedit_create_tsv=1'],
                                input=f'P6\n{width*2} {height*2}\n255\n'.encode() + scaled,
                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                timeout=30, check=True)
        found = matcher.settings_match(result.stdout.decode('utf-8', 'replace'), width*2, height*2)
        match = None if found is None else (found[0]//2, found[1]//2,
                                             (found[2]+1)//2, (found[3]+1)//2)
        if match and last and all(abs(a-b) <= 4 for a, b in zip(match, last)):
            x, y, w, h = match
            return (rect[0]+x, rect[1]+y, w, h)
        last = match
    raise RuntimeError('Settings label not uniquely recognized')
