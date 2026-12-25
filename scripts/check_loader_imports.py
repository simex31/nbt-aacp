#!/usr/bin/env python3
"""Host check: the loader (src/idrive/aa_loader.c) imports only the libc functions in build_qnx.py's LOADER_IMPORTS.

build_qnx.py's check_loader() makes the same test on the QNX build and stops the build when it fails. This script runs
it with the host's gcc and nm, so a new libc call in the loader, or in src/srm/aa_service.h which it includes, shows up
without the QNX toolchain (2026-12-25: strstr there had stopped every QNX build). glibc's own names (__*_chk,
__stack_chk_fail) are not counted, as QNX's qcc does not make them. Without gcc or nm it says so and passes.

    python3 scripts/check_loader_imports.py
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
from build_qnx import LOADER_IMPORTS  # noqa: E402


def main():
    gcc, nm = shutil.which("gcc"), shutil.which("nm")
    if not gcc or not nm:
        print("check_loader_imports: no gcc or nm here, not checked")
        return 0
    with tempfile.TemporaryDirectory() as work:
        stub = Path(work) / "sys"
        stub.mkdir()
        (stub / "pathmgr.h").write_text("int pathmgr_symlink(const char*, const char*);\nint pathmgr_unlink(const char*);\n")
        lib = os.path.join(work, "loader.so")
        built = subprocess.run([gcc, "-O2", "-fPIC", "-shared", "-nostdlib", "-w", "-I" + work,
                                str(ROOT / "src/idrive/aa_loader.c"), "-o", lib], capture_output=True, text=True)
        if built.returncode != 0:
            print("check_loader_imports: the loader did not compile on this host:\n" + built.stderr)
            return 1
        symbols = subprocess.run([nm, "-D", lib], capture_output=True, text=True, check=True).stdout.splitlines()
    imports = {line.split()[-1] for line in symbols if line.split()[:1] == ["U"]}
    imports = {name for name in imports if not (name.startswith("__") and (name.endswith("_chk") or name == "__stack_chk_fail"))}
    extra = sorted(imports - LOADER_IMPORTS)
    if extra:
        print("check_loader_imports: FAIL, the loader imports more than LOADER_IMPORTS: " + ", ".join(extra))
        return 1
    print("check_loader_imports: ok, %d imports, all in LOADER_IMPORTS" % len(imports))
    return 0


if __name__ == "__main__":
    sys.exit(main())
