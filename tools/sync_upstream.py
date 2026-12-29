#!/usr/bin/env python3
"""Audit, diff, fetch, and sync shadcn-cpp against shadcn-ui/ui, vercel/ai-elements, and vercel/ai."""

import argparse
import datetime as dt
import json
import pathlib
import re
import sys
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
MANIFEST_PATH = ROOT / "upstream" / "manifest.json"
DEMOS_PATH = ROOT / "examples" / "gallery" / "demos.cpp"


def http_json(url: str):
    req = urllib.request.Request(url, headers={"User-Agent": "shadcn-cpp-sync/1.0"})
    with urllib.request.urlopen(req, timeout=20) as resp:
        return json.loads(resp.read().decode("utf-8"))


def http_text(url: str) -> str:
    req = urllib.request.Request(url, headers={"User-Agent": "shadcn-cpp-sync/1.0"})
    with urllib.request.urlopen(req, timeout=20) as resp:
        return resp.read().decode("utf-8")


def load_manifest() -> dict:
    return json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def parse_gallery_demos() -> set[str]:
    text = DEMOS_PATH.read_text(encoding="utf-8")
    m = re.search(r"QStringList\s+names\s*\{([^}]+)\}", text)
    if not m:
        return set()
    return set(re.findall(r'"([^"]+)"', m.group(1)))


def verify_local_mapping(manifest: dict) -> list[str]:
    errors: list[str] = []
    demos = parse_gallery_demos()
    header_cache: dict[str, str] = {}

    def check_entry(section: str, name: str, entry: dict):
        hdr = entry["header"]
        hdr_path = ROOT / hdr
        if not hdr_path.exists():
            errors.append(f"[{section}:{name}] missing header {hdr}")
            return
        content = header_cache.setdefault(hdr, hdr_path.read_text(encoding="utf-8"))
        for cls in entry.get("classes", []):
            if not re.search(rf"\b(?:class|struct|enum\s+class)\s+{re.escape(cls)}\b", content):
                errors.append(f"[{section}:{name}] symbol '{cls}' not found in {hdr}")
        demo = entry.get("demo")
        if demo and demo not in demos:
            errors.append(f"[{section}:{name}] demo '{demo}' missing from examples/gallery/demos.cpp")

    for section in ("shadcn_ui", "shadcn_ai_patterns", "vercel_ai_elements", "vercel_ai_sdk_ui"):
        for name, entry in manifest.get(section, {}).items():
            check_entry(section, name, entry)
    return errors


def audit(manifest: dict, offline: bool) -> int:
    errors = verify_local_mapping(manifest)
    if not offline:
        u = manifest["upstreams"]
        # shadcn-ui/ui radix components
        radix_items = http_json(
            f"https://api.github.com/repos/{u['shadcn']['repo']}/contents/{u['shadcn']['ui_path']}"
        )
        radix_names = {x["name"][:-4] for x in radix_items if x["name"].endswith(".tsx")}
        missing_ui = sorted(radix_names - set(manifest["shadcn_ui"].keys()))
        for name in missing_ui:
            errors.append(f"[live:shadcn_ui] unmapped upstream component '{name}'")

        # shadcn-ui/ui AI elements patterns
        ai_docs = http_json(
            f"https://api.github.com/repos/{u['shadcn']['repo']}/contents/{u['shadcn']['ai_elements_docs_path']}"
        )
        ai_names = {x["name"][:-4] for x in ai_docs if x["name"].endswith(".mdx")}
        missing_pat = sorted(ai_names - set(manifest["shadcn_ai_patterns"].keys()))
        for name in missing_pat:
            errors.append(f"[live:shadcn_ai_patterns] unmapped upstream AI pattern '{name}'")

        # shadcn-ui/ui utils
        util_docs = http_json(
            f"https://api.github.com/repos/{u['shadcn']['repo']}/contents/{u['shadcn']['utils_path']}"
        )
        util_names = {x["name"][:-4] for x in util_docs if x["name"].endswith(".mdx")}
        missing_util = sorted(util_names - set(manifest["shadcn_ui"].keys()))
        for name in missing_util:
            errors.append(f"[live:shadcn_utils] unmapped upstream util '{name}'")

        # vercel/ai-elements
        ve_items = http_json(
            f"https://api.github.com/repos/{u['ai_elements']['repo']}/contents/{u['ai_elements']['components_path']}"
        )
        ve_names = {x["name"][:-4] for x in ve_items if x["name"].endswith(".tsx")}
        missing_ve = sorted(ve_names - set(manifest["vercel_ai_elements"].keys()))
        for name in missing_ve:
            errors.append(f"[live:vercel_ai_elements] unmapped upstream element '{name}'")

        print(
            f"Live check complete: shadcn_ui={len(radix_names)} ai_patterns={len(ai_names)} "
            f"utils={len(util_names)} vercel_ai_elements={len(ve_names)}"
        )

    if errors:
        print("AUDIT FAILED:", file=sys.stderr)
        for err in errors:
            print("  -", err, file=sys.stderr)
        return 1

    print(
        f"AUDIT OK: shadcn_ui={len(manifest['shadcn_ui'])} "
        f"shadcn_ai_patterns={len(manifest['shadcn_ai_patterns'])} "
        f"vercel_ai_elements={len(manifest['vercel_ai_elements'])} "
        f"vercel_ai_sdk_ui={len(manifest['vercel_ai_sdk_ui'])}"
    )
    return 0


def diff_upstreams(manifest: dict) -> int:
    for key, info in manifest["upstreams"].items():
        repo = info["repo"]
        sha = info["sha"]
        branch = info["branch"]
        url = f"https://api.github.com/repos/{repo}/compare/{sha}...{branch}"
        data = http_json(url)
        print(f"=== {key} ({repo} {sha}...{branch}): ahead by {data.get('ahead_by', 0)} ===")
        for f in data.get("files", [])[:40]:
            name = f["filename"]
            if any(p in name for p in ("registry/", "packages/elements/src/", "packages/ai/src/ui/", "ai-elements/")):
                print(f"  {f['status']:8s} {name}")
    return 0


def fetch_source(manifest: dict, source_key: str, rel_path: str) -> int:
    info = manifest["upstreams"].get(source_key)
    if not info:
        print(f"Unknown source '{source_key}'. Choose one of: {', '.join(manifest['upstreams'])}", file=sys.stderr)
        return 1
    url = f"https://raw.githubusercontent.com/{info['repo']}/{info['branch']}/{rel_path.lstrip('/')}"
    print(http_text(url))
    return 0


def update_manifest(manifest: dict) -> int:
    for key, info in manifest["upstreams"].items():
        commits = http_json(f"https://api.github.com/repos/{info['repo']}/commits?sha={info['branch']}&per_page=1")
        if commits:
            old = info["sha"]
            info["sha"] = commits[0]["sha"][:7]
            print(f"{key}: {old} -> {info['sha']}")
    manifest["pinned_at"] = dt.date.today().isoformat()
    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Sync and audit shadcn-cpp against upstream libraries.")
    parser.add_argument("--audit", action="store_true", help="Verify manifest mappings against code and (optionally) GitHub.")
    parser.add_argument("--offline", action="store_true", help="Skip GitHub API checks during --audit.")
    parser.add_argument("--diff", action="store_true", help="List upstream commits/files changed since pinned SHAs.")
    parser.add_argument("--fetch", nargs=2, metavar=("SOURCE", "PATH"), help="Fetch raw file from shadcn|ai_elements|ai_sdk.")
    parser.add_argument("--update-manifest", action="store_true", help="Pin manifest SHAs to current upstream HEAD.")
    args = parser.parse_args()

    manifest = load_manifest()
    if args.update_manifest:
        return update_manifest(manifest)
    if args.diff:
        return diff_upstreams(manifest)
    if args.fetch:
        return fetch_source(manifest, args.fetch[0], args.fetch[1])
    return audit(manifest, offline=args.offline)


if __name__ == "__main__":
    raise SystemExit(main())
