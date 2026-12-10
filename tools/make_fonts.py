#!/usr/bin/env python3
"""Erzeugt die LVGL-Schriften und Icon-Tabellen für das Wandpanel.

Benötigt Node.js und im Ordner tools/node_modules:
    npm i lv_font_conv @mdi/font @mdi/js @fontsource/source-sans-3

Ausgabe:
    Wandpanel/font_*.c        LVGL-Schriften (Source Sans 3 + Material Design Icons)
    Wandpanel/Icons.h         Icon-Name -> UTF-8-Zeichen (für die Firmware)
    web/icons.js              Icon-Name -> SVG-Pfad (für Designer/Vorschau)
"""
import json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
NM = os.environ.get("FONT_NODE_MODULES", os.path.join(HERE, "node_modules"))
SKETCH = os.path.join(ROOT, "Wandpanel")
CONV = os.path.join(NM, "lv_font_conv", "lv_font_conv.js")
FS = os.path.join(NM, "@fontsource", "source-sans-3", "files")
MDI_TTF = os.path.join(NM, "@mdi", "font", "fonts", "materialdesignicons-webfont.ttf")

# Latin-1 + gängige Satzzeichen (– — „ “ ” ‚ ‘ ’ … • € → ↑ ↓ −)
LATIN = "0x20-0x7E,0xA0-0xFF,0x2013,0x2014,0x2018-0x201E,0x2022,0x2026,0x20AC,0x2190-0x2193,0x2212"
NUM = "0x20-0x7E,0xB0,0xB2,0xB3,0xB5,0x2013,0x2212"
# sehr große Schrift (Bildschirmschoner, Wert-Größe XL): ASCII ohne Umlaute
DIGITS = "0x20-0x7E,0xB0,0xB2,0xB3,0x2212"

TEXT_FONTS = [  # Name, Gewicht, Größe, Zeichen
    ("font_text_16", 400, 16, LATIN),
    ("font_text_20", 600, 20, LATIN),
    ("font_text_28", 600, 28, LATIN),
    ("font_num_48", 600, 48, NUM),
    ("font_num_96", 600, 96, DIGITS),
]
ICON_FONTS = [("font_icon_24", 24), ("font_icon_40", 40)]


def run(args):
    r = subprocess.run(["node", CONV] + args, capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stderr or r.stdout)


def main():
    names = open(os.path.join(HERE, "icons.txt")).read().split()
    scss = open(os.path.join(NM, "@mdi", "font", "scss", "_variables.scss")).read()
    cp = dict(re.findall(r'"([a-z0-9-]+)": (F[0-9A-F]+)', scss))
    missing = [n for n in names if n not in cp]
    if missing:
        sys.exit("Unbekannte Icons: " + ", ".join(missing))
    codes = ",".join("0x" + cp[n] for n in names)

    for name, weight, size, rng in TEXT_FONTS:
        woff = os.path.join(FS, f"source-sans-3-latin-{weight}-normal.woff")
        run(["--bpp", "4", "--size", str(size), "--no-compress", "--format", "lvgl",
             "--lv-include", "lvgl.h", "--lv-font-name", name,
             "--font", woff, "--range", rng, "-o", os.path.join(SKETCH, name + ".c")])
    for name, size in ICON_FONTS:
        run(["--bpp", "4", "--size", str(size), "--no-compress", "--format", "lvgl",
             "--lv-include", "lvgl.h", "--lv-font-name", name,
             "--font", MDI_TTF, "--range", codes, "-o", os.path.join(SKETCH, name + ".c")])

    # Icons.h: sortierte Tabelle für binäre Suche
    rows = []
    for n in sorted(names):
        u = chr(int(cp[n], 16)).encode("utf-8")
        rows.append('  {"%s", "%s"},' % (n, "".join("\\x%02X" % b for b in u)))
    with open(os.path.join(SKETCH, "Icons.h"), "w") as f:
        f.write("// Automatisch erzeugt von tools/make_fonts.py – nicht von Hand ändern\n")
        f.write("#pragma once\n\nstruct IconEntry { const char *name; const char *glyph; };\n\n")
        f.write("static const IconEntry ICONS[] = {\n" + "\n".join(rows) + "\n};\n")
        f.write("static const size_t ICON_COUNT = sizeof(ICONS) / sizeof(ICONS[0]);\n")

    # web/icons.js aus @mdi/js (SVG-Pfade)
    js = open(os.path.join(NM, "@mdi", "js", "mdi.js")).read()
    paths = dict(re.findall(r'export (?:var|const) (mdi[A-Za-z0-9]+) = "([^"]+)"', js))
    out = {}
    for n in names:
        key = "mdi" + "".join(p[:1].upper() + p[1:] for p in n.split("-"))
        if key not in paths:
            sys.exit("SVG-Pfad fehlt: " + n)
        out[n] = paths[key]
    with open(os.path.join(ROOT, "web", "icons.js"), "w") as f:
        f.write("// Automatisch erzeugt von tools/make_fonts.py (Material Design Icons, Apache 2.0)\n")
        f.write("const ICONS=" + json.dumps(out, separators=(",", ":")) + ";\n")
    print(f"{len(TEXT_FONTS) + len(ICON_FONTS)} Schriften, {len(names)} Icons erzeugt")


if __name__ == "__main__":
    main()
