#!/usr/bin/env python3
"""Langues de l'interface autres que le français et l'anglais, tirées des catalogues de PhotoCraft (craft-i18n).

    python3 tools/gen_languages.py DOSSIER_CRAFT_I18N

DOSSIER_CRAFT_I18N est un clone de https://github.com/storytold/craft-i18n à la révision que nomme `craft-i18n.rev` dans
PhotoCraft. Écrit translations/languages/<code>.tsv : le texte anglais d'Imagine (translations/imagine_en.ts et menus),
une tabulation, sa traduction. Un texte sans traduction n'y figure pas : il s'affiche en anglais, comme dans PhotoCraft.
Un pluriel tient sur une ligne « @plural », les deux formes anglaises puis celles de la langue, séparées par « | », dans
l'ordre des règles CLDR (src/ui/i18n.cpp, pluralForm).
"""
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
# LANGUAGES de PhotoCraft (crates/ui-egui/src/i18n.rs), sans l'anglais ni le français
CODES = ("ja zh-hans zh-hant es ru uk sr-latn bs cs id ko pl de pt-br el nl it hu tr az vi th hi gu kn ml or ar sv fi da nb he ur ro ta ka").split()
OURS = re.compile(r"%L?\d+|%n")
THEIRS = re.compile(r"\{\w+\}")


def unescape(text):
    return re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(m[1], m[1]), text)


def escape(text):
    return text.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t")


def plain(text):
    """Sans touche d'accès (« && » est une esperluette)."""
    return text.replace("&&", "\0").replace("&", "").replace("\0", "&")


def key(text, places):
    text = text.replace("’", "'").replace("“", '"').replace("”", '"').replace("...", "…")
    return places.sub("{}", text).strip()


def catalog(folder):
    """clé -> (texte anglais, traduction) ; les textes de PhotoCraft priment sur ceux que partagent les autres logiciels."""
    exact, name = {}, None
    for file in ("photocraft.tsv", "common.tsv"):
        rows = {}
        if file == "common.tsv" and not (folder / file).exists():  # une langue récente peut n'avoir que le sien
            continue
        for line in (folder / file).read_text(encoding="utf-8").splitlines():
            cells = line.split("\t")
            if line.startswith("#") or len(cells) < 3:
                continue
            context, source, text = cells[0], unescape(cells[1]), unescape(cells[2])
            if context == "@id" and source == "language.name":
                name = name or text
            if context.startswith("@") or not text:
                continue
            k = key(source, THEIRS)
            if k not in rows or not context:  # la ligne sans contexte est le sens courant
                rows[k] = (source, text)
        for k, row in rows.items():
            exact.setdefault(k, row)
    folded = {}
    for k, row in exact.items():
        folded.setdefault(k.lower(), row)
    return exact, folded, name


def translate(text, exact, folded):
    wanted = key(plain(text), OURS)
    for cut in ("", ":", " :", "…"):
        if cut and not wanted.endswith(cut):
            continue
        k = wanted[: len(wanted) - len(cut)] if cut else wanted
        row = exact.get(k) or folded.get(k.lower())
        if not row:
            continue
        source, done = row
        names, places = THEIRS.findall(source), OURS.findall(plain(text))
        if len(set(names)) != len(names) or sorted(THEIRS.findall(done)) != sorted(names) or len(names) != len(places):
            return None
        for a, b in zip(names, places):
            done = done.replace(a, b)
        if places and sorted(OURS.findall(done)) != sorted(places):
            return None  # « %1 % » écrit « %%1 »
        return done.rstrip("…") + "…" if cut == "…" else done + cut.strip()
    return None


def plurals(folder):
    """formes anglaises (clé) -> (textes anglais, formes de la langue) ; « {n} file » n'est que dans le catalogue de PdfCraft"""
    rows = {}
    for file in ("photocraft.tsv", "common.tsv", "pdfcraft.tsv"):
        if not (folder / file).exists():
            continue
        for line in (folder / file).read_text(encoding="utf-8").splitlines():
            cells = line.split("\t")
            if cells[0] == "@plural" and len(cells) > 2 and cells[2]:
                source = unescape(cells[1])
                rows.setdefault(tuple(key(s, THEIRS) for s in source.split("|")), (source.split("|"), unescape(cells[2]).split("|")))
    return rows


def translate_plural(forms, rows):
    row = rows.get(tuple(key(plain(f), OURS) for f in forms))
    if not row:
        return None
    names, places = THEIRS.findall(row[0][-1]), OURS.findall(forms[-1])
    if len(set(names)) != len(names) or len(names) != len(places):
        return None
    out = []
    for done in row[1]:
        if not set(THEIRS.findall(done)) <= set(names):
            return None
        for a, b in zip(names, places):
            done = done.replace(a, b)
        out.append(done)
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    source = pathlib.Path(sys.argv[1]) / "locales"
    texts, counted = set(), set()
    for message in ET.parse(ROOT / "translations/imagine_en.ts").getroot().iter("message"):
        done = message.find("translation")
        if done is None or done.get("type") in ("vanished", "obsolete"):
            continue
        if message.get("numerus") == "yes":
            counted.add(tuple(f.text for f in done.iter("numerusform")))
            continue
        texts.add(done.text or message.findtext("source"))
    for line in (ROOT / "src/ui/menucatalog.inc").read_text(encoding="utf-8").splitlines():
        cells = re.findall(r'"((?:[^"\\]|\\.)*)"', line)
        if len(cells) == 6 and line.startswith("{"):
            texts.update([*cells[4].lstrip("-").split("/"), cells[5]])
    # Menus et bulles de Qt Advanced Docking System
    texts.update(re.findall(r'\{"([^"]+)", QStringLiteral', (ROOT / "src/ui/i18n.cpp").read_text(encoding="utf-8")))
    texts.discard("---")
    out = ROOT / "translations/languages"
    out.mkdir(exist_ok=True)
    for code in CODES:
        exact, folded, name = catalog(source / code)
        rows = {t: translate(t, exact, folded) for t in texts if t}
        rows = {t: r for t, r in rows.items() if r}
        body = "".join(f"{escape(t)}\t{escape(rows[t])}\n" for t in sorted(rows))
        several = plurals(source / code)
        for forms in sorted(counted):
            if done := translate_plural(forms, several):
                body += f"@plural\t{escape('|'.join(forms))}\t{escape('|'.join(done))}\n"
        (out / f"{code}.tsv").write_text(f"@name\t{name}\n{body}", encoding="utf-8")
        print(f"{code:8} {name:20} {len(rows)} / {len(texts)}")


if __name__ == "__main__":
    main()
