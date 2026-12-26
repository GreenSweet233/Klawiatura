#!/usr/bin/env python3
"""Generate the first-pass chunk library for Klawiatura Random Mode.

Usage:
    python tools/chunk-editor/slice_chunks.py
    python tools/chunk-editor/slice_chunks.py --out data/random/chunks.json

Reads assets/data/*/levels/*.json, excludes W8 and special levels, slices
the remaining levels into 640 px wide x 480 px tall chunks, and writes
tools/chunk-editor/chunks.json (or --out).
"""

import argparse
import collections
import glob
import json
import math
import os

CHUNK_WIDTH = 640
CHUNK_HEIGHT = 480
ALIGN = 32
EXTRA_LEFT_DEFAULT = 0
EXTRA_RIGHT_DEFAULT = 0
MAX_EXTRA = 640
FORMAT = "klawiatura-random-chunks"
VERSION = 1

# Actors with global / flow meaning; never emitted into chunk data.
GLOBAL_ACTOR_IDS = {
    1,   # ACT_PLAYER_SPAWN
    6,   # ACT_WARP
    7,   # ACT_CHECKPOINT
    8,   # ACT_CHECKPOINT_EFFECT
    9,   # ACT_GOAL_BAR
    10,  # ACT_GOAL_MARK
    15,  # ACT_AUTOSCROLL
    16,  # ACT_BOUNDS
    53,  # ACT_BOWSER
    54,  # ACT_BOWSER_DEAD
    103, # ACT_PEACH
    104, # ACT_PEACH_CAGE
    137, # ACT_SECRET_TEXT
}

SPECIAL_FLAGS = [
    "hardcore", "lost_map", "funny_tanks", "starman_running",
    "liberation", "stupidity", "ambush",
]

W8_LEVELS = {"8_1.json", "8_2.json", "8_3.json", "8_4.json", "8_4_boss.json"}

# Levels whose layout is a puzzle / boss / corridor and not suitable for slicing.
EXTRA_EXCLUDED = {
    "6_2.json",                 # maze
    "koopa_the_devastator.json",# boss
    "human_laboratory_4.json",  # 800px wide, 162 actors
    "human_laboratory_5.json",  # 3600px wide, 51 actors
    "remix_2.json",             # 11000px wide, 19 actors
    "marble_valley_ambush.json",# ambush by name
}

THEME_HINTS = [
    ("underground", ["Cave Background", "Cave Background 2"]),
    ("castle", ["Castle Background", "Castle Background 2", "Castle Background 3", "Castle Loop Background"]),
    ("starland", ["Starland Background"]),
    ("water", ["Underwater Background"]),
    ("athletic", ["Cliff Background"]),
]

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
DATA_ROOT = os.path.join(ROOT, "assets", "data")


def byte_sum(path):
    total = 0
    with open(path, "rb") as f:
        for b in f.read():
            total += b
    return total


def source_relative(path):
    return os.path.relpath(path, DATA_ROOT).replace("\\", "/")


def is_excluded(name, level):
    if name in W8_LEVELS:
        return "W8"
    if name in EXTRA_EXCLUDED:
        return "special_layout"
    for flag in SPECIAL_FLAGS:
        if level.get(flag):
            return "flag:" + flag
    ids = {a.get("id") for a in level.get("actors", [])}
    if 53 in ids or 103 in ids:
        return "boss_or_peach"
    if 15 in ids:
        return "autoscroll"
    if not level.get("size"):
        return "no_size"
    return None


def guess_theme(level):
    defs = {b.get("def") for b in level.get("backdrops", [])}
    for theme, names in THEME_HINTS:
        if any(n in defs for n in names):
            return theme
    return "overworld"


def collision_slice(cmap, x0, x1):
    px, py = cmap["pos"]
    sx, sy = cmap["size"]
    cw, ch = cmap["cell_size"]
    wx0, wy0 = px, py
    wx1, wy1 = px + sx * cw, py + sy * ch
    if wx1 <= x0 or wx0 >= x1 or wy1 <= 0 or wy0 >= CHUNK_HEIGHT:
        return None

    ix0, ix1 = max(wx0, x0), min(wx1, x1)
    iy0, iy1 = max(wy0, 0), min(wy1, CHUNK_HEIGHT)
    cx0 = max(0, math.floor((ix0 - wx0) / cw))
    cx1 = min(sx, math.ceil((ix1 - wx0) / cw))
    cy0 = max(0, math.floor((iy0 - wy0) / ch))
    cy1 = min(sy, math.ceil((iy1 - wy0) / ch))
    if cx1 <= cx0 or cy1 <= cy0:
        return None

    cells = [
        [cx - cx0, cy - cy0, flags]
        for cx, cy, flags in cmap.get("cells", [])
        if cx0 <= cx < cx1 and cy0 <= cy < cy1
    ]
    if not cells:
        return None

    return {
        "pos": [wx0 + cx0 * cw - x0, wy0 + cy0 * ch],
        "size": [cx1 - cx0, cy1 - cy0],
        "cell_size": [cw, ch],
        "cells": cells,
    }


def backdrop_slice(b, x0, x1):
    pos = b.get("pos", [0, 0, 0])
    bx, by = pos[0], pos[1]
    size = b.get("size")
    if size:
        bw, bh = size[0], size[1]
        if bx + bw <= x0 or bx >= x1:
            return None
        ix0, ix1 = max(bx, x0), min(bx + bw, x1)
        out = dict(b)
        out["pos"] = [ix0 - x0, by] + list(pos[2:])
        out["size"] = [ix1 - ix0, bh]
        return out
    if x0 <= bx < x1:
        out = dict(b)
        out["pos"] = [bx - x0] + list(pos[1:])
        return out
    return None


def actor_slice(a, x0, x1, y0, y1):
    if a.get("id") in GLOBAL_ACTOR_IDS:
        return None
    pos = a.get("pos", [0, 0])
    ax, ay = pos[0], pos[1]
    if not (x0 <= ax < x1 and y0 <= ay < y1):
        return None
    out = json.loads(json.dumps(a))
    out["pos"] = [ax - x0] + list(pos[1:])
    return out


def estimate_edge(level, x, side):
    """First-pass heuristic; review and correct in the HTML editor."""
    lo, hi = (x, x + 64) if side == "entry" else (x - 64, x)
    best_y = None
    for cmap in level.get("collisions", []):
        px, py = cmap["pos"]
        cw, ch = cmap["cell_size"]
        for cx, cy, flags in cmap.get("cells", []):
            if not flags:
                continue
            wx = px + (cx + 0.5) * cw
            wy = py + (cy + 0.5) * ch
            if lo <= wx < hi and 256 <= wy <= CHUNK_HEIGHT:
                if best_y is None or wy < best_y:
                    best_y = wy
    return {
        "ground_y": int(best_y) if best_y is not None else None,
        "open_height": 240,
        "can_land": best_y is not None,
    }


def slice_level(path):
    with open(path, encoding="utf-8") as f:
        level = json.load(f)
    name = os.path.basename(path)
    rel = source_relative(path)
    width = level["size"][0]
    theme = guess_theme(level)
    chunks = []
    for index, x0 in enumerate(range(0, width, CHUNK_WIDTH)):
        x1 = min(x0 + CHUNK_WIDTH, width)
        if x1 - x0 < ALIGN:
            continue
        backdrops = [b for b in (backdrop_slice(b, x0, x1) for b in level.get("backdrops", [])) if b]
        collisions = [c for c in (collision_slice(c, x0, x1) for c in level.get("collisions", [])) if c]
        actors = [a for a in (actor_slice(a, x0, x1, 0, CHUNK_HEIGHT) for a in level.get("actors", [])) if a]
        actors.sort(key=lambda a: (a["pos"][0], a.get("id", 0)))
        chunks.append({
            "id": "%s_c%02d" % (os.path.splitext(name)[0], index),
            "source": rel,
            "source_index": index,
            "theme": theme,
            "role": "middle",
            "allowed": True,
            "weight": 10,
            "bounds": [x0, 0, x1, CHUNK_HEIGHT],
            "width": x1 - x0,
            "height": CHUNK_HEIGHT,
            "extra_width_left": EXTRA_LEFT_DEFAULT,
            "extra_width_right": EXTRA_RIGHT_DEFAULT,
            "extra_width_max": MAX_EXTRA,
            "extra_policy": "blank_or_ground",
            "entry": estimate_edge(level, x0, "entry"),
            "exit": estimate_edge(level, x1, "exit"),
            "tags": [],
            "excluded_regions": [],
            "data": {"backdrops": backdrops, "collisions": collisions, "actors": actors},
        })
    return chunks


def main():
    parser = argparse.ArgumentParser()
    default_out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "chunks.json")
    parser.add_argument("--out", default=default_out)
    args = parser.parse_args()

    sources = sorted(glob.glob(os.path.join(DATA_ROOT, "*", "levels", "*.json")))
    all_chunks = []
    excluded = collections.defaultdict(list)
    checksums = {}
    included = set()

    for path in sources:
        rel = source_relative(path)
        name = os.path.basename(path)
        checksums[rel] = byte_sum(path)
        with open(path, encoding="utf-8") as f:
            level = json.load(f)
        reason = is_excluded(name, level)
        if reason:
            excluded[reason].append(rel)
            continue
        all_chunks.extend(slice_level(path))
        included.add(rel)

    out = {
        "format": FORMAT,
        "version": VERSION,
        "chunk_width": CHUNK_WIDTH,
        "chunk_height": CHUNK_HEIGHT,
        "extra_width": {
            "default_left": EXTRA_LEFT_DEFAULT,
            "default_right": EXTRA_RIGHT_DEFAULT,
            "max": MAX_EXTRA,
            "policies": ["blank_or_ground", "ground_only", "blank_only"],
            "note": "留白/地面余裕，由随机器或系统决定实际拼接宽度；默认 0，编辑器可调。",
        },
        "source_checksums": checksums,
        "excluded_sources": sorted(sum(excluded.values(), [])),
        "exclusion_reasons": {k: sorted(v) for k, v in sorted(excluded.items())},
        "stats": {
            "total_sources": len(sources),
            "included_sources": len(included),
            "excluded_sources": len(sources) - len(included),
            "chunks": len(all_chunks),
            "total_actors": sum(len(c["data"]["actors"]) for c in all_chunks),
            "total_collisions": sum(len(c["data"]["collisions"]) for c in all_chunks),
            "total_backdrops": sum(len(c["data"]["backdrops"]) for c in all_chunks),
        },
        "chunks": all_chunks,
    }

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, separators=(",", ":"))

    print("Wrote", args.out)
    print("Stats:", json.dumps(out["stats"], ensure_ascii=False))
    print("W8 excluded:", len(excluded.get("W8", [])), excluded.get("W8", []))
    print("Other reasons:", {k: len(v) for k, v in sorted(excluded.items()) if k != "W8"})


if __name__ == "__main__":
    main()
