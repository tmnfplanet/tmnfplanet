#!/usr/bin/env python3
"""
Auto-generates TMNFPlanet's AngelScript API reference (docs/downloads/api.json)
and VS Code AngelScript Language Server stubs (docs/downloads/as.predefined)
directly from src/scripting/bindings_*.cpp.
"""

import datetime
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCRIPTING_DIR = ROOT / "src" / "scripting"
DOCS_DOWNLOADS = ROOT / "docs" / "downloads"

BINDING_FILES = [
    "bindings_core.cpp",
    "bindings_ui.cpp",
    "bindings_game.cpp",
    "bindings_net.cpp",
]

NAMESPACE_DOCS = {
    "Global": "Built-in logging helpers available in every plugin without a namespace prefix.",
    "Time": "High-resolution millisecond timers and Unix timestamp formatting.",
    "IO": "Sandboxed file I/O under TMNFPlanet/PluginData, filename sanitization, clipboard, and folder/URL helpers.",
    "Text": "TrackMania formatting-code utilities (e.g. stripping $fff/$o/$s color and style codes).",
    "Shared": "Key-value store for sharing live data between plugins at runtime.",
    "UI": "Dear ImGui windows/controls (for RenderInterface/RenderMenu) plus HUD drawing and F4-movable widgets (for Render).",
    "Game": "Live TrackMania Nations Forever telemetry, race state, map info, checkpoints, medals, vehicle physics, and ghost/replay state.",
    "Input": "Keyboard state polling for hotkeys and interactive tools.",
    "Memory": "SEH-safe low-level memory inspection helpers (read-only/diagnostic use).",
    "Net": "Asynchronous HTTP requests, GBX track/replay downloads, and Replay Bridge status.",
    "Json": "Lightweight handle-based JSON parser for API responses (call Json::Release when done).",
}

LIFECYCLE_CALLBACKS = [
    {"signature": "void Main()", "doc": "Called once when the plugin is loaded or reloaded."},
    {"signature": "void Update(float dt)", "doc": "Called every frame with delta time in seconds."},
    {"signature": "void Render()", "doc": "Called every frame (even when F3 overlay is hidden). Draw HUD widgets here."},
    {"signature": "void RenderInterface()", "doc": "Called every frame while the F3 overlay is visible. Draw ImGui windows here."},
    {"signature": "void RenderMenu()", "doc": "Called inside the F3 Plugins dropdown menu. Add UI::MenuItem entries here."},
    {"signature": "void OnDisabled()", "doc": "Called when the user disables the plugin in the Plugin Manager."},
    {"signature": "void OnDestroyed()", "doc": "Called before unloading or hot-reloading the plugin."},
]


def unescape_cpp_string(raw: str) -> str:
    return raw.replace(r'\"', '"').replace(r'\\', '\\')


def read_project_version() -> str:
    cmake = ROOT / "CMakeLists.txt"
    if cmake.exists():
        m = re.search(r"project\(TMNFPlanet\s+VERSION\s+([0-9\.]+)", cmake.read_text(encoding="utf-8"))
        if m:
            return m.group(1)
    return "0.1.0"


def parse_func_name(sig: str) -> tuple[str, str, bool]:
    """Return (return_type, name, is_property) from an AngelScript declaration."""
    is_prop = bool(re.search(r"\bproperty\s*$", sig))
    m = re.match(r"^\s*(.+?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(", sig)
    if not m:
        return "", sig, is_prop
    ret_type = m.group(1).strip()
    name = m.group(2).strip()
    return ret_type, name, is_prop


def parse_bindings() -> dict:
    namespaces: dict[str, list[dict]] = {}
    types: dict[str, dict] = {}

    ns_re = re.compile(r'SetDefaultNamespace\(\s*"([^"]*)"\s*\)')
    gfunc_re = re.compile(r'RegisterGlobalFunction\(\s*"((?:[^"\\]|\\.)*)"\s*,')
    gprop_re = re.compile(r'RegisterGlobalProperty\(\s*"((?:[^"\\]|\\.)*)"\s*,')
    otype_re = re.compile(r'RegisterObjectType\(\s*"([^"]+)"\s*,')
    obeh_re = re.compile(
        r'RegisterObjectBehaviour\(\s*"([^"]+)"\s*,\s*asBEHAVE_CONSTRUCT\s*,\s*"((?:[^"\\]|\\.)*)"\s*,'
    )
    oprop_re = re.compile(r'RegisterObjectProperty\(\s*"([^"]+)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*,')
    ometh_re = re.compile(r'RegisterObjectMethod\(\s*"([^"]+)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*,')

    for filename in BINDING_FILES:
        path = SCRIPTING_DIR / filename
        if not path.is_file():
            continue

        current_ns = ""
        current_section = ""
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()

        for idx, line in enumerate(lines, start=1):
            stripped = line.strip()

            # Track section/group comments immediately above registrations
            if stripped.startswith("//"):
                comment_text = stripped.lstrip("/").strip()
                if comment_text and not set(comment_text) <= {"-", "=", "*"}:
                    current_section = comment_text
                continue

            m = ns_re.search(line)
            if m:
                current_ns = m.group(1)
                current_section = ""
                continue

            m = otype_re.search(line)
            if m:
                tname = m.group(1)
                types.setdefault(
                    tname,
                    {
                        "name": tname,
                        "constructors": [],
                        "properties": [],
                        "methods": [],
                        "sourceFile": filename,
                        "line": idx,
                    },
                )
                continue

            m = obeh_re.search(line)
            if m:
                tname, raw_sig = m.group(1), unescape_cpp_string(m.group(2))
                ctor_sig = re.sub(r"^\s*void\s+f\s*\(", f"{tname}(", raw_sig)
                types.setdefault(
                    tname,
                    {"name": tname, "constructors": [], "properties": [], "methods": [], "sourceFile": filename, "line": idx},
                )["constructors"].append(ctor_sig)
                continue

            m = oprop_re.search(line)
            if m:
                tname, prop_decl = m.group(1), unescape_cpp_string(m.group(2))
                types.setdefault(
                    tname,
                    {"name": tname, "constructors": [], "properties": [], "methods": [], "sourceFile": filename, "line": idx},
                )["properties"].append(prop_decl)
                continue

            m = ometh_re.search(line)
            if m:
                tname, meth_decl = m.group(1), unescape_cpp_string(m.group(2))
                types.setdefault(
                    tname,
                    {"name": tname, "constructors": [], "properties": [], "methods": [], "sourceFile": filename, "line": idx},
                )["methods"].append(meth_decl)
                continue

            m = gfunc_re.search(line)
            if m:
                sig = unescape_cpp_string(m.group(1))
                ns_key = current_ns if current_ns else "Global"
                ret_type, fname, is_prop = parse_func_name(sig)
                namespaces.setdefault(ns_key, []).append(
                    {
                        "name": fname,
                        "returnType": ret_type,
                        "signature": sig,
                        "isProperty": is_prop,
                        "section": current_section,
                        "sourceFile": filename,
                        "line": idx,
                    }
                )
                continue

            m = gprop_re.search(line)
            if m:
                decl = unescape_cpp_string(m.group(1))
                ns_key = current_ns if current_ns else "Global"
                namespaces.setdefault(ns_key, []).append(
                    {
                        "name": decl.split()[-1],
                        "returnType": " ".join(decl.split()[:-1]),
                        "signature": decl,
                        "isProperty": True,
                        "section": current_section,
                        "sourceFile": filename,
                        "line": idx,
                    }
                )

    ordered_ns_names = [
        "Game",
        "UI",
        "IO",
        "Net",
        "Json",
        "Time",
        "Text",
        "Shared",
        "Input",
        "Memory",
        "Global",
    ]
    for k in sorted(namespaces.keys()):
        if k not in ordered_ns_names:
            ordered_ns_names.append(k)

    ns_list = []
    for ns_name in ordered_ns_names:
        if ns_name not in namespaces:
            continue
        ns_list.append(
            {
                "name": ns_name,
                "description": NAMESPACE_DOCS.get(ns_name, ""),
                "functions": namespaces[ns_name],
            }
        )

    return {
        "version": read_project_version(),
        "generatedAt": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "callbacks": LIFECYCLE_CALLBACKS,
        "types": list(types.values()),
        "namespaces": ns_list,
    }


def generate_predefined(api: dict) -> str:
    out = [
        "// TMNFPlanet AngelScript Predefined API Stubs (as.predefined)",
        f"// Auto-generated from TMNFPlanet v{api['version']} C++ bindings.",
        "// Place this file in your plugin workspace root for VS Code AngelScript autocomplete.",
        "",
    ]

    # Value types (vec2, vec3, vec4)
    for t in api["types"]:
        out.append(f"class {t['name']} {{")
        for p in t["properties"]:
            out.append(f"    {p};")
        for c in t["constructors"]:
            out.append(f"    {c};")
        for m in t["methods"]:
            out.append(f"    {m};")
        out.append("}")
        out.append("")

    # Global & namespaced functions
    for ns in api["namespaces"]:
        ns_name = ns["name"]
        if ns_name == "Global":
            out.append("// Global functions")
            for fn in ns["functions"]:
                out.append(f"{fn['signature']};")
            out.append("")
        else:
            out.append(f"namespace {ns_name} {{")
            for fn in ns["functions"]:
                out.append(f"    {fn['signature']};")
            out.append("}")
            out.append("")

    return "\n".join(out)


def main() -> int:
    DOCS_DOWNLOADS.mkdir(parents=True, exist_ok=True)
    api = parse_bindings()

    total_funcs = sum(len(ns["functions"]) for ns in api["namespaces"])
    if total_funcs == 0:
        print("Error: no AngelScript bindings were parsed.", file=sys.stderr)
        return 1

    api_json_path = DOCS_DOWNLOADS / "api.json"
    api_json_path.write_text(json.dumps(api, indent=2) + "\n", encoding="utf-8")

    predefined_path = DOCS_DOWNLOADS / "as.predefined"
    predefined_path.write_text(generate_predefined(api), encoding="utf-8")

    print(
        f"Generated {api_json_path.name} and {predefined_path.name}: "
        f"{len(api['namespaces'])} namespaces, {total_funcs} functions, {len(api['types'])} value types."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
