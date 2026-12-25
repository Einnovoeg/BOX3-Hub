#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Generate LVGL ARGB8888 icon arrays for BOX3-Hub.

Edits assets/icons/*.svg, renders each at 32x32 with rsvg-convert, and writes
main/ui_icons.c and main/ui_icons.h. Icons are white with an alpha mask so the
UI can tint them with lv_obj_set_style_image_recolor().

Usage: python3 tools/gen_ui_icons.py
"""
import os
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SVG_DIR = os.path.join(ROOT, "assets", "icons")
C_OUT = os.path.join(ROOT, "main", "ui_icons.c")
H_OUT = os.path.join(ROOT, "main", "ui_icons.h")
SIZE = 32

# name -> inner SVG markup (24x24 viewBox, white stroke, transparent bg)
ICONS = {
    "clock": '<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3.2 2"/>',
    "weather": '<circle cx="8" cy="8" r="3"/><path d="M8 2v1.5M8 12.5V14M2 8h1.5M12.5 8H14M3.8 3.8l1 1M11.2 11.2l1 1M12.2 3.8l-1 1M4.8 11.2l-1 1"/><path d="M7 20h10a4 4 0 0 0 .6-7.95A6 6 0 0 0 6 13.5 3.5 3.5 0 0 0 7 20z"/>',
    "sensors": '<path d="M10 14.5V5a2 2 0 1 1 4 0v9.5a4 4 0 1 1-4 0z"/><path d="M12 9v8"/>',
    "radar": '<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="5"/><path d="M12 12l6.4-6.4"/><circle cx="12" cy="12" r="1" fill="#fff" stroke="none"/>',
    "tv": '<rect x="3" y="6" width="18" height="12" rx="2"/><path d="M8 3l4 3 4-3M8 21h8"/>',
    "music": '<path d="M9 18V5l10-2v13"/><circle cx="6.5" cy="18" r="2.5"/><circle cx="16.5" cy="16" r="2.5"/>',
    "radio": '<rect x="3" y="8" width="18" height="12" rx="2"/><circle cx="8" cy="14" r="2.2"/><path d="M12.5 12H18M12.5 15.5H16M17 8L20 3"/>',
    "voice": '<rect x="9" y="2.5" width="6" height="11" rx="3"/><path d="M5.5 11a6.5 6.5 0 0 0 13 0M12 17.5v3.5M8.5 21h7"/>',
    "files": '<path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/>',
    "web": '<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18"/>',
    "wifi": '<path d="M2.5 9.5a14 14 0 0 1 19 0M6 13a9 9 0 0 1 12 0M9.3 16.4a4.5 4.5 0 0 1 5.4 0"/><circle cx="12" cy="19.5" r="1" fill="#fff" stroke="none"/>',
    "camera": '<path d="M4 8h3l2-3h6l2 3h3a1 1 0 0 1 1 1v10a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V9a1 1 0 0 1 1-1z"/><circle cx="12" cy="13.5" r="3.4"/>',
    "wifiscan": '<circle cx="10.5" cy="10.5" r="7"/><path d="M15.7 15.7L21 21M7.5 12.2V10M10.5 12.2V7.5M13.5 12.2V9"/>',
    "channels": '<path d="M4 20V14M8 20V8M12 20V11M16 20V5M20 20V13" stroke-width="2.6"/>',
    "open_wifi": '<rect x="4.5" y="10.5" width="15" height="10" rx="2"/><path d="M8 10.5V7.5a4 4 0 0 1 7.5-1.8"/><circle cx="12" cy="15.5" r="1.3" fill="#fff" stroke="none"/>',
    "lock": '<rect x="5" y="10.5" width="14" height="10" rx="2"/><path d="M8 10.5V7.5a4 4 0 0 1 8 0v3"/>',
    "deauth": '<path d="M3 3l18 18M2.5 9.5a14 14 0 0 1 4.6-2.8M10.3 5.2a14 14 0 0 1 11.2 4.3M6 13a9 9 0 0 1 3.7-2.2M12.8 10.3A9 9 0 0 1 18 13M9.3 16.4a4.5 4.5 0 0 1 4.5-.5"/><circle cx="12" cy="19.5" r="1" fill="#fff" stroke="none"/>',
    "probe": '<circle cx="12" cy="12" r="2" fill="#fff" stroke="none"/><path d="M8.2 15.8a5.4 5.4 0 0 1 0-7.6M15.8 8.2a5.4 5.4 0 0 1 0 7.6M5 19a10 10 0 0 1 0-14M19 5a10 10 0 0 1 0 14"/>',
    "ble": '<path d="M7 7l10 10-5 4V3l5 4L7 17"/>',
    "hosts": '<circle cx="5" cy="12" r="2.4"/><circle cx="19" cy="5.5" r="2.4"/><circle cx="19" cy="18.5" r="2.4"/><path d="M7.2 11l9.6-4.6M7.2 13l9.6 4.6"/>',
    "portscan": '<path d="M9 3v5M15 3v5M7 8h10v4a5 5 0 0 1-10 0zM12 17v4"/>',
    "ping": '<path d="M2.5 12h4l2-6 4 12 3-8 2 2h4"/>',
    "wardrive": '<path d="M12 21s7-6 7-11a7 7 0 1 0-14 0c0 5 7 11 7 11z"/><circle cx="12" cy="10" r="2.4"/>',
    "ir": '<rect x="7.5" y="2" width="9" height="20" rx="2.2"/><circle cx="12" cy="7" r="1.4" fill="#fff" stroke="none"/><path d="M10 11.5h4M10 15h4M12 18.5h.01"/>',
    "irlog": '<path d="M8 5.5h13M8 12h13M8 18.5h13"/><circle cx="3.8" cy="5.5" r="1.2" fill="#fff" stroke="none"/><circle cx="3.8" cy="12" r="1.2" fill="#fff" stroke="none"/><circle cx="3.8" cy="18.5" r="1.2" fill="#fff" stroke="none"/>',
    "usb": '<path d="M12 21V4M9.5 6.5L12 4l2.5 2.5M12 13L7.5 10V7.5M12 16l4.5-3v-2.5"/><circle cx="12" cy="21" r="1.4" fill="#fff" stroke="none"/><circle cx="7.5" cy="6.5" r="1.4" fill="#fff" stroke="none"/><rect x="15" y="9" width="3" height="3" fill="#fff" stroke="none" rx=".5"/>',
    "sysinfo": '<rect x="6.5" y="6.5" width="11" height="11" rx="2"/><rect x="10" y="10" width="4" height="4" rx=".6"/><path d="M9 2.5V6.5M15 2.5V6.5M9 17.5v4M15 17.5v4M2.5 9H6.5M2.5 15H6.5M17.5 9h4M17.5 15h4"/>',
    "settings": '<circle cx="12" cy="12" r="3"/><path d="M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1M18.7 5.3l-2.1 2.1M7.4 16.6l-2.1 2.1"/><circle cx="12" cy="12" r="6.5"/>',
    "about": '<circle cx="12" cy="12" r="9"/><path d="M12 11v6"/><circle cx="12" cy="7.5" r="1" fill="#fff" stroke="none"/>',
    "sleep": '<path d="M20.5 14.5A8.5 8.5 0 0 1 9.5 3.5a8.5 8.5 0 1 0 11 11z"/>',
    "home": '<path d="M3 11l9-8 9 8M5.5 9.5V21h13V9.5M10 21v-6h4v6"/>',
    "menu": '<rect x="3" y="3" width="7" height="7" rx="1.5"/><rect x="14" y="3" width="7" height="7" rx="1.5"/><rect x="3" y="14" width="7" height="7" rx="1.5"/><rect x="14" y="14" width="7" height="7" rx="1.5"/>',
    "back": '<path d="M15 4l-8 8 8 8"/>',
    "bell": '<path d="M6 17V11a6 6 0 1 1 12 0v6l2 2H4zM10 21a2 2 0 0 0 4 0"/>',
    "battery": '<rect x="2" y="7.5" width="17" height="9" rx="2"/><path d="M22 10.5v3"/><rect x="5" y="10.5" width="7" height="3" rx=".6" fill="#fff" stroke="none"/>',
    "skull": '<path d="M6 11a6 6 0 1 1 12 0c0 2-1 3.2-2 4v4.5H8V15c-1-.8-2-2-2-4z"/><circle cx="9.3" cy="11.3" r="1.4" fill="#fff" stroke="none"/><circle cx="14.7" cy="11.3" r="1.4" fill="#fff" stroke="none"/><path d="M10.5 18v2M13.5 18v2"/>',
}


def main():
    os.makedirs(SVG_DIR, exist_ok=True)
    os.makedirs(os.path.dirname(C_OUT), exist_ok=True)
    svg_tpl = (
        '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" '
        'fill="none" stroke="#ffffff" stroke-width="1.9" stroke-linecap="round" '
        'stroke-linejoin="round">{}</svg>\n'
    )
    arrays = []
    decls = []
    for name, body in ICONS.items():
        svg_path = os.path.join(SVG_DIR, name + ".svg")
        with open(svg_path, "w") as f:
            f.write(svg_tpl.format(body))
        with tempfile.TemporaryDirectory() as td:
            png_path = os.path.join(td, name + ".png")
            subprocess.run(
                ["rsvg-convert", "-w", str(SIZE), "-h", str(SIZE), svg_path, "-o", png_path],
                check=True,
            )
            im = Image.open(png_path).convert("RGBA")
        if im.size != (SIZE, SIZE):
            raise SystemExit(f"bad icon size for {name}: {im.size}")
        data = bytearray()
        for alpha in im.getdata():
            # ARGB8888, little-endian bytes B,G,R,A. White RGB, alpha from PNG.
            data += bytes((255, 255, 255, alpha[3]))
        arr_name = f"icon_{name}_map"
        rows = []
        for i in range(0, len(data), 16):
            rows.append("  " + ",".join(f"0x{b:02x}" for b in data[i : i + 16]) + ",")
        arrays.append(
            f"// {name}: 32x32 ARGB8888 icon with alpha mask\n"
            f"static const uint8_t {arr_name}[] __attribute__((aligned(4))) = {{\n"
            + "\n".join(rows)
            + "\n};\n"
            f"const lv_image_dsc_t ui_icon_{name} = {{\n"
            f"  .header = {{ .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,\n"
            f"               .flags = 0, .w = {SIZE}, .h = {SIZE}, .stride = {SIZE * 4} }},\n"
            f"  .data_size = sizeof({arr_name}),\n"
            f"  .data = {arr_name},\n"
            f"}};\n"
        )
        decls.append(f"extern const lv_image_dsc_t ui_icon_{name};")

    with open(H_OUT, "w") as f:
        f.write(
            "// SPDX-License-Identifier: AGPL-3.0-or-later\n"
            "// BOX3-Hub UI icons — generated by tools/gen_ui_icons.py. Do not edit.\n"
            "#pragma once\n#include \"lvgl.h\"\n\n"
            + "\n".join(decls)
            + "\n"
        )
    with open(C_OUT, "w") as f:
        f.write(
            "// SPDX-License-Identifier: AGPL-3.0-or-later\n"
            "// BOX3-Hub UI icons — generated by tools/gen_ui_icons.py. Do not edit.\n"
            "// Sources: assets/icons/*.svg (project-owned, GPL-3.0-or-later).\n"
            "#include \"ui_icons.h\"\n\n"
            + "\n".join(arrays)
        )
    print(f"generated {len(ICONS)} icons -> {C_OUT}")


if __name__ == "__main__":
    sys.exit(main())
