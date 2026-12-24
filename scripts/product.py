#!/usr/bin/env python3
"""The product's name, in one place (wired-only branch, 2026-12-24: BimmerConnect Lite, so that it and valinet's
nbt-aacp can both be installed on one head unit without sharing a folder, a plug-in or a boot hook).

NAME is what people read (installer, About page, README); ID names the folders, the iDrive plug-in and its libraries
on the car; LOWER names the boot hook's libraries and the USB stick file.

To rename the product: python3 scripts/product.py "New Name"
It replaces the current names everywhere in the repository (except upstream's history: CHANGELOG.md, docs/history,
and the dated lines of CHANGELOG-wired.md), renames the files that carry them, and writes the new name here. Then
rebuild. A car with the old name installed keeps it as a separate install: uninstall that with its own installer.
"""
import re
import subprocess
import sys
from pathlib import Path

NAME = 'BimmerConnect Lite'

ROOT = Path(__file__).resolve().parent.parent
SKIP = ('CHANGELOG.md', 'CHANGELOG-wired.md', 'docs/history/')


def ids(name):
    """the three forms of a name: shown, folder/plug-in id, lower-case library and file id"""
    ident = re.sub(r'[^A-Za-z0-9]', '', name)
    return name, ident, ident.lower()


NAME, ID, LOWER = ids(NAME)


def files():
    out = subprocess.run(['git', 'ls-files'], cwd=ROOT, capture_output=True, text=True, check=True).stdout
    return [p for p in out.split('\n') if p and not p.startswith(SKIP)]


def main(argv):
    if len(argv) != 2 or not ids(argv[1])[1]:
        sys.exit('usage: python3 scripts/product.py "New Name"   (now: %s)' % NAME)
    new = ids(argv[1])
    # longest first, so the shown name is replaced before the id inside it
    pairs = sorted(zip((NAME, ID, LOWER), new), key=lambda p: -len(p[0]))
    changed = 0
    for rel in files():
        path = ROOT / rel
        try:
            text = path.read_bytes().decode('utf-8')   # bytes: line endings stay as they are
        except (UnicodeDecodeError, IsADirectoryError, FileNotFoundError):
            continue
        out = text
        for old, rep in pairs:
            out = out.replace(old, rep)
        if rel == 'scripts/product.py':
            out = re.sub(r"^NAME = '.*'$", "NAME = '%s'" % argv[1].replace("'", ""), text, count=1, flags=re.M)
        if out != text:
            path.write_bytes(out.encode('utf-8'))
            changed += 1
    for rel in files():
        name = Path(rel).name
        new_name = name
        for old, rep in pairs:
            new_name = new_name.replace(old, rep)
        if new_name != name:
            subprocess.run(['git', 'mv', rel, str(Path(rel).with_name(new_name))], cwd=ROOT, check=True)
    print('%s -> %s: %d files changed' % (NAME, new[0], changed))


if __name__ == '__main__':
    main(sys.argv)
