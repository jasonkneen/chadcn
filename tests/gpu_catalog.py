#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compare native Metal window captures with the Qt raster reference. Requires Pillow."""

import argparse
import json
import os
from pathlib import Path
import statistics
import subprocess

from PIL import Image, ImageChops, ImageStat


def capture(executable, output, theme, renderer, rtl):
    target = output / f"{theme}-{renderer}"
    target.mkdir(parents=True, exist_ok=False)
    cmd = [str(executable), "--capture-all", str(target), "--gpu-stats"]
    if renderer == "painter":
        cmd.append("--painter")
    if theme == "dark":
        cmd.append("--dark")
    if rtl:
        cmd.append("--rtl")
    log = target.with_suffix(".jsonl")
    env = dict(os.environ, MTL_DEBUG_LAYER="1", QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM="1")
    print(f"Capturing {theme} {renderer}", flush=True)
    with log.open("w") as out, target.with_suffix(".log").open("w") as err:
        subprocess.run(cmd, stdout=out, stderr=err, env=env, timeout=600, check=True)
    rows = [json.loads(line) for line in log.read_text().splitlines() if line.startswith("{")]
    index = {row["component"]: row for row in rows}
    files = {p.name for p in target.glob("*.png")}
    if not rows or len(index) != len(rows) or files != {f"{name}-{theme}.png" for name in index}:
        raise RuntimeError(f"{target} has missing, duplicate or unexpected captures")
    return target, index


def compare(args, theme, failures):
    gpu, rows = capture(args.gallery, args.output, theme, "metal", args.rtl)
    cpu, reference = capture(args.gallery, args.output, theme, "painter", args.rtl)
    if rows.keys() != reference.keys() or len(rows) < args.minimum:
        raise RuntimeError(f"Incomplete catalog in {theme} mode ({len(rows)} captures)")
    for name, row in rows.items():
        filename = f"{name}-{theme}.png"
        if not all(row[k] for k in ("metal", "frames", "draws", "widgets")):
            failures.append(f"{filename} has no active Metal controls")
        if row["raster"] or row["fallbacks"] or row["error"]:
            failures.append(f"{filename} has an error or a software fallback")
        if name == "menubar" and (row["text"] < 4 or row["glyphs"] < 4):
            failures.append(f"{filename} is missing menu labels")
        if reference[name]["metal"]:
            failures.append(f"{filename} has no raster reference")
        a = Image.open(gpu / filename).convert("RGB")
        b = Image.open(cpu / filename).convert("RGB")
        if a.size != b.size:
            failures.append(f"{filename} changed size from {b.size} to {a.size}")
            continue
        if min(statistics.mean(ImageStat.Stat(img).stddev) for img in (a, b)) < 1:
            failures.append(f"{filename} is blank")
        diff = ImageChops.difference(a, b)
        row["rgbMAE"] = statistics.mean(ImageStat.Stat(diff).mean) / 255
        if row["rgbMAE"] > args.max_error:
            failures.append(f"{filename} RGB error {row['rgbMAE']:.3%} exceeds {args.max_error:.3%}")
    worst = max(rows.values(), key=lambda row: row.get("rgbMAE", 0))
    mean = statistics.mean(row.get("rgbMAE", 0) for row in rows.values())
    print(f"{theme}  {len(rows)} captures  mean {mean:.4%}  "
          f"worst {worst['component']} {worst.get('rgbMAE', 0):.4%}", flush=True)
    return rows


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("gallery", type=Path, help="Metal-enabled gallery executable")
    p.add_argument("output", type=Path, help="New output directory for screenshots and results")
    p.add_argument("--minimum", type=int, default=150, help="Expected minimum gallery size")
    p.add_argument("--max-error", type=float, default=.015, help="Normalized per-image RGB error limit")
    p.add_argument("--rtl", action="store_true", help="Use a right-to-left layout")
    args = p.parse_args()
    args.gallery = args.gallery.resolve(strict=True)
    args.output.mkdir(exist_ok=True, parents=True)
    failures = []
    results = {mode: compare(args, mode, failures) for mode in ("light", "dark")}
    if results["light"].keys() != results["dark"].keys():
        failures.append("Different component sets for light and dark")
    results["failures"] = failures
    (args.output / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main()
