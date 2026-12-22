#!/usr/bin/env python3
"""
Cross-platform packager and validator for TMNFPlanet public plugins.
Used both locally and by GitHub Actions to validate PRs and build docs/downloads/.
"""

import argparse
import datetime
import json
import pathlib
import re
import shutil
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
PLUGINS_DIR = ROOT / "plugins"
DOCS_DOWNLOADS = ROOT / "docs" / "downloads"
DOCS_ZIPS = DOCS_DOWNLOADS / "plugins"
DOCS_RAW = DOCS_DOWNLOADS / "raw"

PRIVATE_PLUGINS = {"FlyingRespawns", "RunRewind"}
ALLOWED_EXTENSIONS = {".as", ".toml", ".txt", ".md", ".json", ".ini"}
DISALLOWED_EXTENSIONS = {".exe", ".dll", ".bat", ".cmd", ".ps1", ".vbs", ".msi", ".scr", ".com"}
REQUIRED_FIELDS = ("name", "author", "category", "version", "description")
VALID_CATEGORIES = {"HUD", "Maps", "Records", "Replays", "Stats", "Utilities", "Fun", "Developer"}


def parse_info_toml(toml_path: pathlib.Path) -> dict:
    meta = {}
    text = toml_path.read_text(encoding="utf-8")
    for line in text.splitlines():
        m = re.match(r'^\s*(name|author|category|version|description|repo)\s*=\s*"(.*)"\s*$', line)
        if m:
            meta[m.group(1)] = m.group(2).strip()
    return meta


def read_project_version() -> str:
    cmake = ROOT / "CMakeLists.txt"
    if cmake.exists():
        m = re.search(r"project\(TMNFPlanet\s+VERSION\s+([0-9\.]+)", cmake.read_text(encoding="utf-8"))
        if m:
            return m.group(1)
    return "0.1.0"


def validate_plugins() -> tuple[list[tuple[pathlib.Path, dict, list[pathlib.Path]]], list[str]]:
    errors = []
    valid_plugins = []

    if not PLUGINS_DIR.is_dir():
        return [], ["plugins/ directory does not exist."]

    for entry in sorted(PLUGINS_DIR.iterdir(), key=lambda p: p.name.lower()):
        if not entry.is_dir():
            continue
        if entry.name in PRIVATE_PLUGINS:
            continue

        if not re.match(r"^[A-Za-z0-9][A-Za-z0-9_-]{1,48}$", entry.name):
            errors.append(f"[{entry.name}] Folder name must be 2-49 alphanumeric, underscore, or hyphen characters.")

        toml_path = entry / "info.toml"
        if not toml_path.is_file():
            errors.append(f"[{entry.name}] Missing required info.toml.")
            continue

        meta = parse_info_toml(toml_path)
        for field in REQUIRED_FIELDS:
            if not meta.get(field):
                errors.append(f"[{entry.name}] info.toml missing required field '{field}'.")

        files = sorted([p for p in entry.rglob("*") if p.is_file()])
        has_as = any(f.suffix.lower() == ".as" for f in files)
        if not has_as:
            errors.append(f"[{entry.name}] Must contain at least one .as AngelScript file.")

        for f in files:
            ext = f.suffix.lower()
            if ext in DISALLOWED_EXTENSIONS:
                errors.append(f"[{entry.name}] Disallowed file type: {f.relative_to(entry)}")
            elif ext not in ALLOWED_EXTENSIONS:
                errors.append(f"[{entry.name}] Unsupported file type '{ext}': {f.relative_to(entry)}")

        valid_plugins.append((entry, meta, files))

    return valid_plugins, errors


def clean_dir(path: pathlib.Path) -> None:
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True, exist_ok=True)


def package_all(plugins: list[tuple[pathlib.Path, dict, list[pathlib.Path]]]) -> None:
    clean_dir(DOCS_ZIPS)
    clean_dir(DOCS_RAW)

    all_zip_path = DOCS_DOWNLOADS / "TMNFPlanet-AllPlugins.zip"
    if all_zip_path.exists():
        all_zip_path.unlink()

    catalog = []

    with zipfile.ZipFile(all_zip_path, "w", compression=zipfile.ZIP_DEFLATED) as all_zip:
        for plugin_dir, meta, files in plugins:
            pid = plugin_dir.name
            zip_path = DOCS_ZIPS / f"{pid}.zip"
            raw_dest = DOCS_RAW / pid
            raw_dest.mkdir(parents=True, exist_ok=True)

            rel_files = []
            source_bytes = 0

            with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as pzip:
                for f in files:
                    rel = f.relative_to(plugin_dir).as_posix()
                    pzip.write(f, arcname=f"{pid}/{rel}")
                    all_zip.write(f, arcname=f"TMNFPlanet/Plugins/{pid}/{rel}")

                    out_raw = raw_dest / rel
                    out_raw.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(f, out_raw)

                    rel_files.append(rel)
                    source_bytes += f.stat().st_size

            author = meta.get("author", "Community")
            entry = {
                "id": pid,
                "name": meta.get("name", pid),
                "author": author,
                "official": author.lower() == "tmnfplanet",
                "category": meta.get("category", "Utilities"),
                "version": meta.get("version", "0.1.0"),
                "description": meta.get("description", ""),
                "files": rel_files,
                "zipUrl": f"downloads/plugins/{pid}.zip",
                "zipBytes": zip_path.stat().st_size,
                "sourceBytes": source_bytes,
            }
            if meta.get("repo"):
                entry["repo"] = meta["repo"]
            catalog.append(entry)

    manifest = {
        "version": read_project_version(),
        "generatedAt": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "allPluginsZip": "downloads/TMNFPlanet-AllPlugins.zip",
        "allPluginsBytes": all_zip_path.stat().st_size,
        "plugins": catalog,
    }

    (DOCS_DOWNLOADS / "plugins.json").write_text(
        json.dumps(manifest, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"Packaged {len(catalog)} public plugins into {DOCS_DOWNLOADS}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate and package TMNFPlanet public plugins.")
    parser.add_argument("--validate", action="store_true", help="Only validate plugins without writing downloads.")
    args = parser.parse_args()

    plugins, errors = validate_plugins()
    if errors:
        print("Plugin validation failed:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print(f"Validated {len(plugins)} public plugins with 0 errors.")
    if not args.validate:
        package_all(plugins)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
