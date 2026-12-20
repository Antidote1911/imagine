#!/usr/bin/env python3
"""Lire un rapport Imagine hors ligne et résoudre les adresses avec les symboles de sa version."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile


def run(*command):
    # Sur un .debug séparé, readelf peut signaler l'absence normale de l'interpréteur ELF.
    result = subprocess.run(command, text=True, capture_output=True, env={**os.environ, "LC_ALL": "C"})
    if result.returncode:
        raise ValueError(result.stderr.strip() or f"Échec de {command[0]} ({result.returncode})")
    return result.stdout.strip()


def symbols(path, folder, report):
    base = 0
    expected = report["native"].get("buildId")
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as archive:
            path = folder / "imagine.debug"
            with archive.open(path.name) as src, path.open("wb") as dst:
                shutil.copyfileobj(src, dst)
            if not expected:
                sha = archive.read("sha256.txt").decode("ascii").strip()
                if not sha or sha != report["build"].get("sha256"):
                    raise ValueError("Le binaire Windows ne correspond pas au rapport.")
                base = int(archive.read("image-base.txt").strip(), 16)
                return path, base
    if not expected:
        raise ValueError("Le rapport ne contient pas d’identifiant ELF. Pour Windows, fournir le ZIP de symboles.")
    found = re.search(r"Build ID: ([0-9a-f]+)", run("readelf", "-n", str(path.resolve())))
    if not found or found[1] != expected:
        raise ValueError("L’identifiant ELF ne correspond pas au rapport. Utiliser les symboles de la construction exacte.")
    return path, base


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rapport", type=Path)
    parser.add_argument("--symbols", type=Path, help="ZIP de symboles Imagine, binaire ELF ou fichier .debug")
    parser.add_argument("--addr2line", default="addr2line", help="commande addr2line, éventuellement celle de MinGW")
    parser.add_argument("--events", type=int, default=15, help="nombre d’événements à afficher, entre 0 et 100")
    args = parser.parse_args()
    try:
        report = json.loads(args.rapport.read_text(encoding="utf-8"))
        if report["schema"] != 1:
            raise ValueError("Format de rapport inconnu.")
        build = report["build"]
        print("Imagine", build["version"], build.get("revision", ""), report["status"], report["startedUtc"])
        print(report["system"]["os"], report.get("graphics", {}).get("renderer", ""), report["native"].get("buildId", ""))
        n = max(0, min(100, args.events))
        for event in report["events"][-n:] if n else []:
            doc = event.get("document", {})
            target = doc.get("active", {})
            tool = event.get("tool", {})
            info = event.get("details", {})
            keys = "+".join(k for k in ("ctrl", "alt", "shift", "meta") if info.get(k))
            context = [info.get("id"), keys, tool.get("name") or tool.get("id"), tool.get("sample"),
                       target.get("type"), target.get("target"), "vide" if target.get("empty") else ""]
            print(f'{event["elapsedMs"]:>8} ms  {event["step"]}', " · ".join(filter(None, context)))
        if report["events"]:
            last = report["events"][-1]
            doc = next((e["document"] for e in reversed(report["events"]) if e.get("document")), None)
            if doc:
                print(f'Dernier document observé {doc["width"]} × {doc["height"]}, {doc["mode"]} {doc["bits"]} bits, '
                      f'{doc["layers"]} calques, historique {doc["historyIndex"]}/{doc["historyCount"]}')
            mem = last.get("memoryMiB", {})
            if mem:
                print("Mémoire (Mio)", "Imagine", mem.get("resident", "?"), "pic", mem.get("peakResident", "?"),
                      "disponible", mem.get("available", "?"), "/", mem.get("total", "?"))
        if report.get("journalWriteFailed"):
            print("Journal incomplet (erreur d’écriture).")
        fault = report.get("fault")
        if not fault:
            print("Aucune exception native enregistrée.")
            return
        main_thread = report["native"].get("mainThread")
        role = "principal" if main_thread == fault["thread"] else "secondaire" if main_thread else ""
        print(fault["reason"], "fil", role, fault["thread"], fault.get("access", ""), "adresse proche de zéro" if fault.get("nearNull") else "")
        with tempfile.TemporaryDirectory() as folder:
            if args.symbols:
                path, base = symbols(args.symbols, Path(folder), report)
            for i, frame in enumerate([fault["instruction"], *fault["callers"]]):
                match = re.fullmatch(r"imagine(?:[.]exe)?[+]0x([0-9a-fA-F]{1,16})", frame)
                if match and args.symbols:
                    address = hex(base + int(match[1], 16))
                    line = run(args.addr2line, "-C", "-f", "-i", "-p", "-e", str(path.resolve()), address)
                    # Après -ffile-prefix-map, addr2line concatène parfois les deux chemins relatifs.
                    frame += "  " + line.replace("./build/./", "./")
                print(f"#{i} {frame}")
    except (OSError, ValueError, KeyError, TypeError, AttributeError, IndexError, zipfile.BadZipFile) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
