#!/usr/bin/env python3
"""Package the native library, manifest, icon, and original resources."""
from __future__ import annotations

import argparse
import shutil
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    library = args.library.resolve()
    if not library.is_file():
        raise SystemExit(f"Native library not found: {library}")
    if library.name != "libambientsounds.so":
        raise SystemExit("The Android library must be named libambientsounds.so")

    with tempfile.TemporaryDirectory() as temporary:
        package = Path(temporary) / "ambientsounds"
        package.mkdir()
        shutil.copy2(ROOT / "dist/manifest.json", package / "manifest.json")
        shutil.copy2(ROOT / "assets/icon.png", package / "icon.png")
        shutil.copy2(library, package / "libambientsounds.so")
        shutil.copytree(ROOT / "assets/ambientsounds", package / "assets/ambientsounds")

        args.output.parent.mkdir(parents=True, exist_ok=True)
        levipack = args.output.with_suffix(".levipack")
        with zipfile.ZipFile(levipack, "w", compression=zipfile.ZIP_DEFLATED) as archive:
            for path in sorted(package.rglob("*")):
                if path.is_file():
                    archive.write(path, Path("ambientsounds") / path.relative_to(package))

        with zipfile.ZipFile(args.output, "w", compression=zipfile.ZIP_DEFLATED) as archive:
            archive.write(levipack, levipack.name)
        levipack.unlink()

    print(f"Packaged {args.output} containing {args.output.with_suffix('.levipack').name}")


if __name__ == "__main__":
    main()
