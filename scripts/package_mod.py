#!/usr/bin/env python3
"""Package libambientsounds.so, manifest.json, icon.png and resources/ into .levipack.

Mirrors PresenceFootsteps' scripts/package_levipack.py: every entry lives at the
archive root (manifest.json, libambientsounds.so, icon.png, resources/...), and
the manifest is generated from src/as6/Version.hpp instead of being hand-edited.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import zipfile
from pathlib import Path

MULTILINE_DECL = re.compile(
    r'inline\s+constexpr\s+std::string_view\s+(Name|Author|Description|Version)\s*=\s*((?:"(?:\\.|[^"\\])*"\s*)+);',
    re.MULTILINE,
)
STRING_LITERAL = re.compile(r'"((?:\\.|[^"\\])*)"')
REQUIRED_VALUES = ("Name", "Author", "Description", "Version")


def parse_version(path: Path) -> dict[str, str]:
    text = path.read_text(encoding="utf-8")
    values: dict[str, str] = {}
    for match in MULTILINE_DECL.finditer(text):
        key = match.group(1)
        values[key] = "".join(
            bytes(literal.group(1), "utf-8").decode("unicode_escape")
            for literal in STRING_LITERAL.finditer(match.group(2))
        )
    missing = [name for name in REQUIRED_VALUES if not values.get(name)]
    if missing:
        raise ValueError("Missing version metadata: " + ", ".join(missing))
    return values


def build_manifest(values: dict[str, str]) -> dict[str, object]:
    return {
        "type": "preload-native",
        "name": values["Name"],
        "author": values["Author"],
        "description": values["Description"],
        "version": values["Version"],
        "entry": "libambientsounds.so",
        "icon": "icon.png",
        "overwrite_files": ["icon.png"],
        "overwrite_folders": [
            # Current layout: resources/ambientsounds (LeviLauncher convention).
            "resources/ambientsounds",
            # Legacy layout: an early package copied assets/ambientsounds alongside
            # resources/. Listing it makes new packages remove the stale duplicate.
            "assets/ambientsounds",
        ],
    }


def write_package(library: Path, assets_dir: Path, version_header: Path, output: Path) -> None:
    icon = assets_dir / "icon.png"
    resource_root = assets_dir / "ambientsounds"
    if not library.is_file():
        raise FileNotFoundError(f"Library not found: {library}")
    if not icon.is_file():
        raise FileNotFoundError(f"Icon not found: {icon}")
    if not resource_root.is_dir():
        raise FileNotFoundError(f"Resource folder not found: {resource_root}")

    manifest = build_manifest(parse_version(version_header))
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        output.unlink()

    manifest_bytes = (json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    expected_entries: dict[str, int] = {}

    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        archive.writestr("manifest.json", manifest_bytes)
        expected_entries["manifest.json"] = len(manifest_bytes)

        archive.write(library, "libambientsounds.so")
        expected_entries["libambientsounds.so"] = library.stat().st_size

        archive.write(icon, "icon.png")
        expected_entries["icon.png"] = icon.stat().st_size

        for file_path in sorted(resource_root.rglob("*")):
            if not file_path.is_file():
                continue
            arc_name = "resources/ambientsounds/" + file_path.relative_to(resource_root).as_posix()
            archive.write(file_path, arc_name)
            expected_entries[arc_name] = file_path.stat().st_size

    with zipfile.ZipFile(output, "r") as archive:
        names = set(archive.namelist())
        if names != set(expected_entries):
            raise RuntimeError("Archive entry mismatch")
        if json.loads(archive.read("manifest.json")) != manifest:
            raise RuntimeError("Manifest verification failed")
        for arc_name, size in expected_entries.items():
            if archive.getinfo(arc_name).file_size != size:
                raise RuntimeError(f"Size verification failed for {arc_name}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True, type=Path)
    parser.add_argument("--assets-dir", required=True, type=Path)
    parser.add_argument("--version-header", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    try:
        write_package(
            args.library.resolve(),
            args.assets_dir.resolve(),
            args.version_header.resolve(),
            args.output.resolve(),
        )
    except Exception as error:
        print(error, file=sys.stderr)
        return 1
    print(args.output.resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
