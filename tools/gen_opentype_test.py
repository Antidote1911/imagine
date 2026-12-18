"""Construit la petite police originale de ui_test, sans dépendre des polices installées.

Relancer avec uv run --no-project --with fonttools python3 tools/gen_opentype_test.py.
"""

from pathlib import Path

from fontTools.feaLib.builder import addOpenTypeFeaturesFromString
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen


def rectangle(width):
    pen = TTGlyphPen(None)
    if width:
        pen.moveTo((50, 0))
        pen.lineTo((50, 650))
        pen.lineTo((50 + width, 650))
        pen.lineTo((50 + width, 0))
        pen.closePath()
    return pen.glyph()


font = FontBuilder(1000, isTTF=True)
font.setupGlyphOrder([".notdef", "space", "A", "B", "alpha", "one"])
font.setupCharacterMap({32: "space", 65: "A", 66: "B", 945: "alpha", 49: "one"})
font.setupGlyf({name: rectangle(i * 65 if name != "space" else 0)
                for i, name in enumerate(font.font.getGlyphOrder())})
font.setupHorizontalMetrics({name: (600, 50) for name in font.font.getGlyphOrder()})
font.setupHorizontalHeader(ascent=800, descent=-200)
font.setupNameTable({"familyName": "Imagine Language Test", "styleName": "Regular",
                     "fullName": "Imagine Language Test Regular", "psName": "ImagineLanguageTest-Regular"})
font.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
font.setupPost()
font.font.recalcTimestamp = False
font.font["head"].created = font.font["head"].modified = 3800000000
# Le néerlandais ne garde que locl dans les deux tables. Les autres langues latines
# prennent les fonctions par défaut. Le grec possède sa propre table de substitution.
addOpenTypeFeaturesFromString(font.font, """
    feature locl {
        script latn; language NLD exclude_dflt;
        sub B by A;
        pos B 10;
    } locl;
    feature clig { script latn; language dflt; sub A B by A; } clig;
    feature frac { script latn; language dflt; sub one by B; } frac;
    feature ss01 { script latn; language dflt; sub A by B; } ss01;
    feature lnum { script latn; language dflt; sub one by A; } lnum;
    feature pnum { script latn; language dflt; pos one 20; } pnum;
    feature ordn { script latn; language dflt; pos A 15; } ordn;
    feature swsh { script grek; language dflt; sub alpha by B; } swsh;
""")
font.save(Path(__file__).resolve().parents[1] / "tests" / "fixtures" / "opentype.ttf")
