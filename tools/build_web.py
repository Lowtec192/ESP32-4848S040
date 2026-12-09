#!/usr/bin/env python3
"""Packt die Dateien aus web/ gzip-komprimiert in Wandpanel/WebAssets.h.
Nach jeder Änderung in web/ ausführen:  python3 tools/build_web.py
"""
import gzip, os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
WEB = os.path.join(ROOT, "web")
OUT = os.path.join(ROOT, "Wandpanel", "WebAssets.h")

# Datei, URL, MIME-Typ, Login nötig
FILES = [
    ("index.html", "/", "text/html; charset=utf-8", True),
    ("style.css", "/style.css", "text/css", True),
    ("icons.js", "/icons.js", "application/javascript", True),
    ("app.js", "/app.js", "application/javascript", True),
    ("favicon.svg", "/favicon.svg", "image/svg+xml", False),
]


def main():
    parts, table, total = [], [], 0
    for i, (fn, url, mime, prot) in enumerate(FILES):
        raw = open(os.path.join(WEB, fn), "rb").read()
        gz = gzip.compress(raw, 9, mtime=0)
        total += len(gz)
        body = ",".join(str(b) for b in gz)
        parts.append(f"static const uint8_t WA_{i}[] PROGMEM = {{{body}}};")
        table.append(f'  {{"{url}", "{mime}", WA_{i}, {len(gz)}, {"true" if prot else "false"}}},')
    with open(OUT, "w") as f:
        f.write("// Automatisch erzeugt von tools/build_web.py – nicht von Hand ändern\n#pragma once\n#include <Arduino.h>\n\n")
        f.write("struct WebAsset { const char *path; const char *mime; const uint8_t *data; size_t len; bool protect; };\n\n")
        f.write("\n".join(parts) + "\n\n")
        f.write("static const WebAsset WEB_ASSETS[] = {\n" + "\n".join(table) + "\n};\n")
        f.write("static const size_t WEB_ASSET_COUNT = sizeof(WEB_ASSETS) / sizeof(WEB_ASSETS[0]);\n")
    print(f"WebAssets.h: {len(FILES)} Dateien, {total} Bytes gzip")


if __name__ == "__main__":
    main()
