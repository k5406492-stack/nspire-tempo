"""Inter (SIL Open Font License: free to embed) as 4-bit pictures of letters: src/font.c.
  py -3.13 tools\\make_font.py Inter.woff2        needs fontTools and brotli"""
import sys
from pathlib import Path

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
from PySide6.QtCore import Qt
from PySide6.QtGui import QFont, QFontDatabase, QFontMetrics, QGuiApplication, QImage, QPainter

HERE = Path(__file__).resolve().parent.parent
app = QGuiApplication(["x", "-platform", "offscreen"])
TEXT = "".join(map(chr, range(32, 127))) + "\u2190\u2192\u00b7"       # the last three: \x7f \x80 \x81
NUMBERS = "0123456789- "
FONTS = [("FONT_TEXT", 13, 450, 14, TEXT), ("FONT_BOLD", 13, 650, 14, TEXT), ("FONT_SMALL", 11, 550, 14, TEXT),
         ("FONT_TITLE", 17, 680, 20, TEXT), ("FONT_SPEED", 27, 650, 28, NUMBERS), ("FONT_BIG", 40, 680, 32, NUMBERS)]
out = ["/* Made by tools/make_font.py from Inter, copyright 2016 The Inter Project Authors, SIL Open Font",
       " * License 1.1: licenses/INTER-OFL.txt */", '#include "paint.h"']
(HERE / "build" / "font").mkdir(parents=True, exist_ok=True)
for name, px, weight, optical, chars in FONTS:
    f = instantiateVariableFont(TTFont(sys.argv[1]), {"wght": weight, "opsz": optical})
    f.flavor = None
    for n in f["name"].names:                      # a family of its own, or Qt takes the first one loaded for all
        if n.nameID in (1, 4, 6, 16):
            n.string = name.replace("_", "")
    path = HERE / "build" / "font" / f"{name}.ttf"
    f.save(path)
    font = QFont(QFontDatabase.applicationFontFamilies(QFontDatabase.addApplicationFont(str(path)))[0])
    font.setPixelSize(px)
    font.setHintingPreference(QFont.PreferVerticalHinting)
    font.setFeature(QFont.Tag("tnum"), 1)          # digits all as wide as each other
    m = QFontMetrics(font)
    h, asc = m.height(), m.ascent()
    data, glyphs = [], []
    for c in chars:
        w = m.horizontalAdvance(c)
        img = QImage(w + 4, h, QImage.Format_Grayscale8)
        img.fill(0)
        p = QPainter(img)
        p.setFont(font), p.setPen(Qt.white), p.drawText(1, asc, c), p.end()
        cols = w + 2
        a = [round(img.pixelColor(x, y).red() * 15 / 255) for y in range(h) for x in range(cols)]
        glyphs.append((len(data), cols, w))
        a += [0] * (len(a) % 2)
        data += [a[i] << 4 | a[i + 1] for i in range(0, len(a), 2)]
    codes = [ord(c) if ord(c) < 127 else 127 + i - 95 for i, c in enumerate(chars)]
    out.append(f"static const uint8_t {name}_D[] = {{" + ",".join(map(str, data)) + "};")
    out.append(f"static const Glyph {name}_G[] = {{" + ",".join(f"{{{k},{o},{c},{w}}}" for k, (o, c, w) in zip(codes, glyphs)) + "};")
    out.append(f"const Font {name} = {{{name}_G, {name}_D, {len(chars)}, {h}}};")
    print(name, "height", h, "ascent", asc, len(data), "bytes")
dst = HERE / "src" / "font.c"
dst.write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
print(dst, dst.stat().st_size)
