"""Construit deux faces originales de la même famille pour ui_test (une fixe et une variable).

Relancer avec uv run --no-project --with fonttools python3 tools/gen_variable_test.py.
"""

from pathlib import Path

from fontTools.designspaceLib import DesignSpaceDocument
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.varLib import build

FAMILY = "Imagine Axes Test"
OUT = Path(__file__).resolve().parents[1] / "tests" / "fixtures"


def face(style, weight, advance, lean=0):
    font = FontBuilder(1000, isTTF=True)
    font.setupGlyphOrder([".notdef", "space", "A"])
    font.setupCharacterMap({32: "space", 65: "A"})
    pen = TTGlyphPen(None)
    pen.moveTo((50, 0))
    pen.lineTo((50 + lean, 650))
    pen.lineTo((advance - 50 + lean, 650))
    pen.lineTo((advance - 50, 0))
    pen.closePath()
    font.setupGlyf({".notdef": TTGlyphPen(None).glyph(), "space": TTGlyphPen(None).glyph(), "A": pen.glyph()})
    font.setupHorizontalMetrics({".notdef": (500, 0), "space": (250, 0), "A": (advance, 50)})
    font.setupHorizontalHeader(ascent=800, descent=-200)
    font.setupNameTable({"familyName": FAMILY, "styleName": style, "fullName": FAMILY + " " + style,
                         "psName": "ImagineAxesTest-" + style, "typographicFamily": FAMILY, "typographicSubfamily": style})
    font.setupOS2(usWeightClass=weight, sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
    font.setupPost()
    font.font.recalcTimestamp = False
    font.font["head"].created = font.font["head"].modified = 3800000000
    return font.font


# À graisse 400, le A fixe avance de 570 unités, le variable de 500.
face("Regular", 400, 570).save(OUT / "axes-regular.ttf")
doc = DesignSpaceDocument()
doc.addAxisDescriptor(tag="wght", name="Weight", minimum=300, default=300, maximum=900)
doc.addAxisDescriptor(tag="wdth", name="Width", minimum=75, default=100, maximum=100)
doc.addAxisDescriptor(tag="slnt", name="Slant", minimum=-10, default=0, maximum=0)
doc.addAxisDescriptor(tag="ital", name="Italic", minimum=0, default=0, maximum=1)
# Chaque axe change l'avance d'une quantité distincte, mesurable sans comparer des images.
for weight, width, slant, italic in [(300, 100, 0, 0), (900, 100, 0, 0), (300, 75, 0, 0), (300, 100, -10, 0), (300, 100, 0, 1)]:
    coords = {"Weight": weight, "Width": width, "Slant": slant, "Italic": italic}
    src = doc.addSourceDescriptor(name=f"master-{weight}-{width}-{slant}-{italic}", location=coords)
    lean = -10 * slant + 50 * italic
    src.font = face("Light", weight, 300 + weight // 2 + (width - 100) * 7 + lean, lean)
for style, weight, width, slant in [("Light", 300, 100, 0), ("Light Condensed", 300, 75, 0), ("Bold", 700, 100, 0), ("Light Oblique", 300, 100, -5)]:
    doc.addInstanceDescriptor(familyName=FAMILY, styleName=style, location={"Weight": weight, "Width": width, "Slant": slant, "Italic": 0})
variable, _, _ = build(doc)
variable.save(OUT / "axes-variable.ttf")
