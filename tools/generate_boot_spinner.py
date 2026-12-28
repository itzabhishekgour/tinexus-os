#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate the canonical 60-frame Tinexus boot/shutdown spinner assets.

Shared visual spec (must match src/common/include/common/SplashRenderer.hpp):
  - Ring: 3 px stroke on a 32 px reference ring (ratio 3.0 / 32.0)
  - Radius: 13.5 px on a 32 px reference ring (ratio 13.5 / 32.0)
  - Arc: 100 degrees, rounded caps, #F4F2ED
  - Track: full circle, #FFFFFF at 14% alpha
  - Period: 1.2 s per revolution (60 frames -> 50 fps / 20 ms per frame)
"""

from __future__ import annotations

import argparse
import math
import os
import shutil
import struct
import zlib
from pathlib import Path

FRAME_COUNT = 60
ARC_DEGREES = 100.0
STROKE_RATIO = 3.0 / 32.0
RADIUS_RATIO = 13.5 / 32.0
TRACK_ALPHA = 0.14
ARC_RGB = (244.0, 242.0, 237.0)  # #F4F2ED
BG_RGB = (25, 24, 22)  # #191816
OUTPUT_SIZE = 64  # 1:1 at 4K (3840x2160), clean downscale on 1080p/1440p


def clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def wrap_pi(angle: float) -> float:
    while angle > math.pi:
        angle -= 2.0 * math.pi
    while angle < -math.pi:
        angle += 2.0 * math.pi
    return angle


def render_spinner_rgba(size: int, frame_idx: int) -> bytes:
    cx = size * 0.5
    cy = size * 0.5
    stroke = size * STROKE_RATIO
    hw = stroke * 0.5
    r = size * RADIUS_RATIO

    sweep = math.radians(ARC_DEGREES)
    ha = sweep * 0.5
    a0 = -math.pi * 0.5 + 2.0 * math.pi * (frame_idx / FRAME_COUNT)
    a1 = a0 + sweep
    am = a0 + ha

    e0x = cx + r * math.cos(a0)
    e0y = cy + r * math.sin(a0)
    e1x = cx + r * math.cos(a1)
    e1y = cy + r * math.sin(a1)

    buf = bytearray(size * size * 4)
    idx = 0
    for y in range(size):
        py = y + 0.5
        dy = py - cy
        for x in range(size):
            px = x + 0.5
            dx = px - cx
            dist_c = math.hypot(dx, dy)

            d_track = abs(dist_c - r) - hw
            cov_track = clamp01(0.5 - d_track) * TRACK_ALPHA

            ang = math.atan2(dy, dx)
            if abs(wrap_pi(ang - am)) <= ha:
                d_arc = d_track
            else:
                d0 = math.hypot(px - e0x, py - e0y)
                d1 = math.hypot(px - e1x, py - e1y)
                d_arc = (d0 if d0 < d1 else d1) - hw
            cov_arc = clamp01(0.5 - d_arc)

            inv_arc = 1.0 - cov_arc
            out_a = cov_arc + cov_track * inv_arc
            if out_a <= 1e-4:
                idx += 4
                continue

            pr = ARC_RGB[0] * cov_arc + 255.0 * cov_track * inv_arc
            pg = ARC_RGB[1] * cov_arc + 255.0 * cov_track * inv_arc
            pb = ARC_RGB[2] * cov_arc + 255.0 * cov_track * inv_arc

            # Straight (unpremultiplied) RGBA PNG for Plymouth image loading.
            buf[idx + 0] = min(255, max(0, int(round(pr / out_a))))
            buf[idx + 1] = min(255, max(0, int(round(pg / out_a))))
            buf[idx + 2] = min(255, max(0, int(round(pb / out_a))))
            buf[idx + 3] = min(255, max(0, int(round(out_a * 255.0))))
            idx += 4
    return bytes(buf)


def png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_rgba_png(path: Path, width: int, height: int, rgba: bytes) -> None:
    stride = width * 4
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        raw.extend(rgba[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=9)
    png = b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr) + png_chunk(b"IDAT", idat) + png_chunk(b"IEND", b"")
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_bytes(png)
    os.replace(tmp, path)


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate Tinexus 60-frame boot spinner PNGs")
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "data" / "plymouth" / "themes" / "tinexus",
        help="Destination directory for spinner-XX.png files",
    )
    parser.add_argument(
        "--size",
        type=int,
        default=OUTPUT_SIZE,
        help="Output square PNG dimension in pixels (default: 64)",
    )
    parser.add_argument(
        "--copy-logo",
        action="store_true",
        help="Copy assets/logo/tinexus-logo-256.png to <out-dir>/logo.png",
    )
    args = parser.parse_args()

    out_dir: Path = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    for old in out_dir.glob("spinner-*.png"):
        old.unlink()

    for i in range(FRAME_COUNT):
        rgba = render_spinner_rgba(args.size, i)
        write_rgba_png(out_dir / f"spinner-{i:02d}.png", args.size, args.size, rgba)

    if args.copy_logo:
        repo_root = Path(__file__).resolve().parent.parent
        logo_src = repo_root / "assets" / "logo" / "tinexus-logo-256.png"
        if logo_src.is_file():
            shutil.copy2(logo_src, out_dir / "logo.png")

    print(f"Generated {FRAME_COUNT} spinner frames ({args.size}x{args.size}) in {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
