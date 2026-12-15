#!/usr/bin/env python3
"""Construit le site GitHub Pages dans un dossier (par défaut build-site).

Accueil : site/home.html et site/texts.json (anglais, français). Documentation : les fichiers docs/*.md. Les nombres
d'outils et de commandes viennent de la ligne « Avancement » de todo.md. Demande le module Python « markdown ».
Échoue si un lien interne ne mène à rien.
"""
import html
import json
import posixpath
import re
import shutil
import sys
from pathlib import Path

import markdown
from markdown.extensions.toc import slugify_unicode

ROOT = Path(__file__).resolve().parent.parent
OUT = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build-site").resolve()
REPO = "https://github.com/Antidote1911/imagine"
SITE = "https://antidote1911.github.io/imagine/"
LANGS = ("en", "fr")
DOCS = ("features", "shortcuts", "plugins", "building")
GALLERY = {"c0": ("coloredPencil", "cutout", "posterEdges", "paletteKnife"), "c3": ("basRelief", "graphicPen", "photocopy", "chrome"),
           "c4": ("glowingEdges",), "c5": ("craquelure", "patchwork", "stainedGlass")}
EYE = ('<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" aria-hidden="true">'
       '<path d="M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12Z"/><circle cx="12" cy="12" r="3"/></svg>')

TEXTS = json.loads((ROOT / "site/texts.json").read_text(encoding="utf-8"))


def text(key, lang):
    s = TEXTS[key][LANGS.index(lang)]
    if lang == "fr":  # espaces insécables de la ponctuation française
        s = re.sub(r" ([:;?!»])", " \\1", s).replace("« ", "« ")
    return html.escape(s)


def fill(template, language, **values):
    out = re.sub(r"\{t:(\w+)\}", lambda m: text(m[1], language), template)
    return re.sub(r"\{(\w+)\}", lambda m: str(values[m[1]]), out)


def home(lang, root):
    done = re.search(r"Avancement : menus (\d+)/(\d+), outils (\d+)/(\d+)", (ROOT / "todo.md").read_text(encoding="utf-8"))
    menus, menus_all, tools, tools_all = done.groups()
    button = lambda k: f'<button data-fx="{k}" aria-pressed="{"true" if k == "stainedGlass" else "false"}">{text(k, lang)}</button>'
    filters = f'<div class="orig">{button("original")}</div>' + "".join(
        f"<div><h3>{text(c, lang)}</h3>{''.join(map(button, keys))}</div>" for c, keys in GALLERY.items())
    features = "".join(f"<div><dt>{text(f'd{i}h', lang)}</dt><dd>{text(f'd{i}', lang)}</dd></div>" for i in range(1, 9))
    page = fill((ROOT / "site/home.html").read_text(encoding="utf-8"), lang, root=root, lang=lang, eye=EYE, tools=tools, menus=menus,
                filters=filters, features=features, releases=f"{REPO}/releases", total="{total}")
    # les deux totaux sont dans les textes ({total})
    return page.replace("{total}", tools_all, 1).replace("{total}", menus_all, 1)


def doc_link(url, lang):
    """Lien d'un fichier de docs/ : page du site, ou fichier du dépôt sur GitHub."""
    if re.match(r"[a-z]+:|#", url):
        return url
    path, _, anchor = url.partition("#")
    full = posixpath.normpath(posixpath.join("docs", path))
    if not (ROOT / full).exists():
        raise SystemExit(f"lien cassé dans docs/ : {url}")
    m = re.fullmatch(r"(?:docs/)?(\w+?)(\.fr)?\.md", full)
    if m and (m[1] in DOCS or full.startswith("README")):
        target = "fr" if m[2] else "en"
        prefix = "" if target == lang else ("fr/" if target == "fr" else "../")
        return f"{prefix}{'index' if m[1] == 'README' else m[1]}.html" + (f"#{anchor}" if anchor else "")
    return f"{REPO}/blob/master/{full}" + (f"#{anchor}" if anchor else "")


def doc(name, lang):
    source = (ROOT / "docs" / f"{name}{'.fr' if lang == 'fr' else ''}.md").read_text(encoding="utf-8")
    source = re.sub(r"^\[(?:English|Français)\].*\n", "", source, count=1, flags=re.M)  # l'en-tête du site le remplace
    md = markdown.Markdown(extensions=["tables", "fenced_code", "sane_lists", "toc"],
                           extension_configs={"toc": {"slugify": slugify_unicode}}, tab_length=2)
    body = md.convert(source)
    body = re.sub(r'(href|src)="([^"]+)"', lambda m: f'{m[1]}="{doc_link(m[2], lang)}"', body)
    body = body.replace("<table>", '<div class="scroll"><table>').replace("</table>", "</table></div>")
    heads = md.toc_tokens[0]
    toc = "".join(f'<a href="#{h["id"]}">{h["name"]}</a>' for h in heads["children"])
    return heads["name"], f'<nav class="toc" aria-label="{text("onpage", lang)}"><b>{text("onpage", lang)}</b>{toc}</nav>\n<article>{body}</article>'


def check():
    """Chaque lien interne mène à un fichier, et à une ancre qui existe."""
    pages = {p: p.read_text(encoding="utf-8") for p in OUT.rglob("*.html")}
    bad = []
    for page, content in pages.items():
        for url in re.findall(r'(?:href|src)="([^"]+)"', content):
            if re.match(r"[a-z]+:", url):
                continue
            path, _, anchor = html.unescape(url).partition("#")
            target = (page.parent / path).resolve() if path else page
            if not target.is_file() or (anchor and target in pages and f'id="{anchor}"' not in pages[target]):
                bad.append(f"{page.relative_to(OUT)} : {url}")
    if bad:
        raise SystemExit("liens internes cassés :\n" + "\n".join(bad))
    return len(pages)


def main():
    if OUT.exists():
        if not (OUT / ".nojekyll").exists():
            raise SystemExit(f"{OUT} existe et n'est pas un site construit par ce script")
        shutil.rmtree(OUT)
    shutil.copytree(ROOT / "site", OUT, ignore=shutil.ignore_patterns("*.html", "texts.json"))
    (OUT / "fr").mkdir()
    (OUT / ".nojekyll").touch()
    template = (ROOT / "site/page.html").read_text(encoding="utf-8")
    for lang in LANGS:
        root, other = ("../", "en") if lang == "fr" else ("", "fr")
        for name in ("index", *DOCS):
            if name == "index":
                title, content, kind = text("title", lang), home(lang, root), "home"
            else:
                title, content = doc(name, lang)
                title, kind = f"{title} · Imagine", "docs"
            nav = "".join(f'<a href="{d}.html"{" aria-current=page" if d == name else ""}>{text("nav_" + d, lang)}</a>' for d in DOCS[:3])
            nav += f'<a href="index.html#download">{text("nav_download", lang)}</a>'
            file = "" if name == "index" else f"{name}.html"
            page = fill(template, lang, lang=lang, title=title, root=root, kind=kind, nav=nav, content=content, repo=REPO, site=SITE,
                        path=("fr/" if lang == "fr" else "") + file, path_en=file, path_fr="fr/" + file,
                        other=("../" if lang == "fr" else "fr/") + f"{name}.html", other_code=other)
            (OUT / ("fr" if lang == "fr" else "") / f"{name}.html").write_text(page, encoding="utf-8")
    print(f"{check()} pages dans {OUT}")


if __name__ == "__main__":
    main()
