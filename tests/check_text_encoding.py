#!/usr/bin/env python3
"""Falha se o código tiver texto corrompido por conversão de encoding.

Detecta '?' no lugar de letras acentuadas (ex.: "Tradu??o") e UTF-8 lido como
Latin-1 (ex.: "requisiÃ§Ã£o"). A tabela de reparo de mojibake em app.cpp
(pares {"Ã©", "é"}) é permitida.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
QUESTION = re.compile(r'"[^"\n]*[A-Za-zÀ-ÿ]\?+[a-zà-ÿ][^"\n]*"')
LATIN1 = re.compile(r"[ÃÂ][\u0080-\u00BF]")
REPAIR_PAIR = re.compile(r'^\s*\{"[^"]+", "[^"]+"\},\s*$')

problems = []
scan_paths = (
    sorted((ROOT / "src").rglob("*.cpp"))
    + sorted((ROOT / "include").rglob("*.hpp"))
    + sorted((ROOT / "hub" / "src").rglob("*.cpp"))
    + sorted((ROOT / "hub" / "src").rglob("*.hpp"))
    + sorted((ROOT / "hub" / "src").rglob("*.c"))
    + sorted((ROOT / "hub" / "src").rglob("*.h"))
)
for path in scan_paths:
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if REPAIR_PAIR.match(line):
            continue
        if (QUESTION.search(line) and "://" not in line) or LATIN1.search(line):
            problems.append(f"{path.relative_to(ROOT)}:{number}: {line.strip()}")

if problems:
    print("Texto com encoding corrompido:")
    print("\n".join(problems))
    sys.exit(1)
print("encoding: ok")
