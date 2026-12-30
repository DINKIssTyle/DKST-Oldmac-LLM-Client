#!/usr/bin/env python3
# Created by DINKIssTyle on 2026.
# Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
"""
Generate Classic Mac OS icon family resources (System 7.0 B&W through Mac OS 9.2.2 32-bit)
from a source PNG image:
  - ICN# (32x32 1-bit + mask)  & ics# (16x16 1-bit + mask)  [System 6/7.0 B&W]
  - ICON (32x32 1-bit)                                       [About dialog / legacy]
  - icl4 (32x32 4-bit 16-col)  & ics4 (16x16 4-bit 16-col)  [System 7.0+ 16-color]
  - icl8 (32x32 8-bit 256-col) & ics8 (16x16 8-bit 256-col) [System 7.0+ 256-color]
  - icns (32x32 & 16x16 32-bit RGB + 8-bit alpha + legacy)  [Mac OS 8.5 - 9.2.2]
  - BNDL / FREF / DKLM(0) / vers(1)                         [Finder icon binding]

Uses ffmpeg for high-quality Lanczos resampling and pure Python standard library for
quantization, RLE packing, and Rez output.
"""

import argparse
import os
import struct
import subprocess
import sys
import zlib
from typing import List, Tuple

RGB = Tuple[int, int, int]
RGBA = Tuple[int, int, int, int]

# Apple Standard 4-bit System CLUT (16 colors)
MAC_CLUT_4: List[RGB] = [
    (0xFF, 0xFF, 0xFF),  # 0: White
    (0xFC, 0xF3, 0x05),  # 1: Yellow
    (0xFF, 0x64, 0x02),  # 2: Orange
    (0xDD, 0x08, 0x06),  # 3: Red
    (0xF2, 0x08, 0x84),  # 4: Magenta
    (0x46, 0x00, 0xA5),  # 5: Purple
    (0x00, 0x00, 0xD4),  # 6: Blue
    (0x02, 0xAB, 0xEA),  # 7: Cyan
    (0x1F, 0xB7, 0x14),  # 8: Green
    (0x00, 0x64, 0x11),  # 9: Dark Green
    (0x56, 0x2C, 0x05),  # 10: Brown
    (0x90, 0x71, 0x3A),  # 11: Tan
    (0xC0, 0xC0, 0xC0),  # 12: Light Gray
    (0x80, 0x80, 0x80),  # 13: Medium Gray
    (0x40, 0x40, 0x40),  # 14: Dark Gray
    (0x00, 0x00, 0x00),  # 15: Black
]


def build_mac_clut_8() -> List[RGB]:
    """Build the exact Apple Macintosh standard 8-bit System CLUT (256 colors)."""
    levels = [0xFF, 0xCC, 0x99, 0x66, 0x33, 0x00]
    pal: List[RGB] = []
    # Indices 0..214: 6x6x6 cube minus (0,0,0) which lives at index 255
    for r in levels:
        for g in levels:
            for b in levels:
                if r == 0 and g == 0 and b == 0:
                    continue
                pal.append((r, g, b))
    ramps = [0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11]
    # 215..224: Red ramp
    for v in ramps:
        pal.append((v, 0, 0))
    # 225..234: Green ramp
    for v in ramps:
        pal.append((0, v, 0))
    # 235..244: Blue ramp
    for v in ramps:
        pal.append((0, 0, v))
    # 245..254: Gray ramp
    for v in ramps:
        pal.append((v, v, v))
    # 255: Black
    pal.append((0, 0, 0))
    assert len(pal) == 256
    return pal


MAC_CLUT_8: List[RGB] = build_mac_clut_8()


def load_rgba_scaled(src_path: str, size: int) -> List[RGBA]:
    """Scale source PNG to size x size RGBA using ffmpeg Lanczos."""
    cmd = [
        "ffmpeg", "-v", "error", "-i", src_path,
        "-vf", f"scale={size}:{size}:flags=lanczos",
        "-f", "rawvideo", "-pix_fmt", "rgba", "-"
    ]
    raw = subprocess.check_output(cmd)
    expected = size * size * 4
    if len(raw) != expected:
        raise RuntimeError(f"Expected {expected} bytes from ffmpeg, got {len(raw)}")
    pixels: List[RGBA] = []
    for i in range(0, expected, 4):
        pixels.append((raw[i], raw[i + 1], raw[i + 2], raw[i + 3]))
    return pixels


def color_dist_sq(c1: RGB, c2: RGB) -> int:
    """Weighted perceptual RGB squared distance."""
    dr = c1[0] - c2[0]
    dg = c1[1] - c2[1]
    db = c1[2] - c2[2]
    rmean = (c1[0] + c2[0]) // 2
    return (((512 + rmean) * dr * dr) >> 8) + 4 * dg * dg + (((767 - rmean) * db * db) >> 8)


def nearest_palette_index(rgb: RGB, palette: List[RGB]) -> int:
    best_i = 0
    best_d = 1 << 60
    for i, c in enumerate(palette):
        d = color_dist_sq(rgb, c)
        if d < best_d:
            best_d = d
            best_i = i
    return best_i


def build_1bit_mask(pixels: List[RGBA], size: int, threshold: int = 96) -> List[int]:
    return [1 if a >= threshold else 0 for (_, _, _, a) in pixels]


def build_1bit_bw_from_bw_source(pixels: List[RGBA], mask: List[int], size: int) -> List[int]:
    """
    Convert a dedicated high-res B&W pixel-art icon (with halftone shading) cleanly
    to 1-bit Classic Mac OS icon (1=black, 0=white):
    - Crisp 1px black silhouette border
    - Solid dark regions (luma < 95) -> black (1)
    - Solid bright regions (luma > 185) -> white (0)
    - Averaged halftone regions (95..185) -> crisp 1px 50% checkerboard ((x + y) & 1)
    """
    bits = [0] * (size * size)
    for y in range(size):
        for x in range(size):
            idx = y * size + x
            if not mask[idx]:
                bits[idx] = 0
                continue

            is_edge = (
                x == 0 or x == size - 1 or y == 0 or y == size - 1
                or not mask[idx - 1] or not mask[idx + 1]
                or not mask[idx - size] or not mask[idx + size]
            )
            if is_edge:
                bits[idx] = 1
                continue

            r, g, b, _ = pixels[idx]
            luma = (299 * r + 587 * g + 114 * b) // 1000
            if luma < 105:
                bits[idx] = 1
            elif luma > 168:
                bits[idx] = 0
            else:
                bits[idx] = (x + y) & 1
    return bits


def build_1bit_bw(pixels: List[RGBA], mask: List[int], size: int) -> List[int]:
    """
    Create a crisp Classic Mac OS 1-bit B&W icon (1=black, 0=white):
    - Crisp 1px black border around the silhouette mask
    - Bright white & bright cyan features -> white (0) so face, eyes, nose, DKST pop
    - Dark gray / black / navy visor -> black (1)
    - Mid-tone slate-blue right half -> 50% checkerboard halftone to keep diagonal split
    """
    bits = [0] * (size * size)
    for y in range(size):
        for x in range(size):
            idx = y * size + x
            if not mask[idx]:
                bits[idx] = 0
                continue

            # Check if on silhouette edge -> draw 1px crisp black outline
            is_edge = (
                x == 0 or x == size - 1 or y == 0 or y == size - 1
                or not mask[idx - 1] or not mask[idx + 1]
                or not mask[idx - size] or not mask[idx + size]
            )
            if is_edge:
                bits[idx] = 1
                continue

            r, g, b, _ = pixels[idx]
            luma = (299 * r + 587 * g + 114 * b) // 1000
            is_cyan_accent = (b - r >= 45) and (g >= 115) and (b >= 150)

            if is_cyan_accent or luma >= 152:
                bits[idx] = 0  # White
            elif luma < 74:
                bits[idx] = 1  # Solid black
            else:
                # Mid-tone slate blue -> 50% checkerboard halftone
                bits[idx] = (x + y) & 1
    return bits


def pack_1bit(bits: List[int], size: int) -> bytes:
    out = bytearray()
    for y in range(size):
        for bx in range(0, size, 8):
            val = 0
            for k in range(8):
                val = (val << 1) | (bits[y * size + bx + k] & 1)
            out.append(val)
    return bytes(out)


def quantize_indexed(pixels: List[RGBA], mask: List[int], size: int,
                     palette: List[RGB], dither: bool = False,
                     boost_cyan_idx: int = -1) -> List[int]:
    """Quantize RGBA pixels to a Classic Mac OS CLUT, keeping outside-mask as white (0)."""
    # Work buffer in float RGB for optional light Floyd-Steinberg dithering
    buf = [[float(r), float(g), float(b)] for (r, g, b, _) in pixels]
    indices = [0] * (size * size)
    for y in range(size):
        for x in range(size):
            idx = y * size + x
            if not mask[idx]:
                indices[idx] = 0
                continue
            r = max(0, min(255, int(round(buf[idx][0]))))
            g = max(0, min(255, int(round(buf[idx][1]))))
            b = max(0, min(255, int(round(buf[idx][2]))))
            # Preserve glowing cyan robot eyes/nose on 4-bit 16-color displays (without catching slate-blue bg)
            if boost_cyan_idx >= 0 and (b - r >= 48) and (g - r >= 24) and (b >= 145):
                indices[idx] = boost_cyan_idx
                continue
            # Keep neutral/near-gray pixels strictly grayscale in 4-bit CLUT (avoid brown tint on dark grays)
            if boost_cyan_idx >= 0 and (max(r, g, b) - min(r, g, b) <= 12):
                luma = (299 * r + 587 * g + 114 * b) // 1000
                if luma >= 224:
                    indices[idx] = 0   # White
                elif luma >= 160:
                    indices[idx] = 12  # Light Gray
                elif luma >= 96:
                    indices[idx] = 13  # Medium Gray
                elif luma >= 34:
                    indices[idx] = 14  # Dark Gray
                else:
                    indices[idx] = 15  # Black
                continue
            pi = nearest_palette_index((r, g, b), palette)
            indices[idx] = pi
            if dither:
                pr, pg, pb = palette[pi]
                # Gentle 50% error diffusion to avoid noisy speckles on small icons
                er = (r - pr) * 0.5
                eg = (g - pg) * 0.5
                eb = (b - pb) * 0.5
                for dx, dy, w in ((1, 0, 7 / 16), (-1, 1, 3 / 16), (0, 1, 5 / 16), (1, 1, 1 / 16)):
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < size and 0 <= ny < size and mask[ny * size + nx]:
                        nidx = ny * size + nx
                        buf[nidx][0] += er * w
                        buf[nidx][1] += eg * w
                        buf[nidx][2] += eb * w
    return indices


def pack_4bit(indices: List[int]) -> bytes:
    out = bytearray()
    for i in range(0, len(indices), 2):
        out.append(((indices[i] & 0xF) << 4) | (indices[i + 1] & 0xF))
    return bytes(out)


def pack_icns_rle_channel(channel: bytes) -> bytes:
    """Apple ICNS PackBits-style RLE compression for a single R/G/B channel."""
    out = bytearray()
    n = len(channel)
    i = 0
    while i < n:
        # Check for run of >= 3 identical bytes
        run = 1
        while i + run < n and channel[i + run] == channel[i] and run < 130:
            run += 1
        if run >= 3:
            out.append(run + 125)  # 0x80..0xFF represents run length 3..130
            out.append(channel[i])
            i += run
        else:
            start = i
            i += 1
            while i < n and (i - start) < 128:
                if i + 2 < n and channel[i] == channel[i + 1] == channel[i + 2]:
                    break
                i += 1
            lit_len = i - start
            out.append(lit_len - 1)  # 0x00..0x7F represents literal length 1..128
            out.extend(channel[start:i])
    return bytes(out)


def pack_icns_rgb_rle(pixels: List[RGBA]) -> bytes:
    r_ch = bytes(p[0] for p in pixels)
    g_ch = bytes(p[1] for p in pixels)
    b_ch = bytes(p[2] for p in pixels)
    return (
        pack_icns_rle_channel(r_ch)
        + pack_icns_rle_channel(g_ch)
        + pack_icns_rle_channel(b_ch)
    )


def pack_icns_chunk(tag: bytes, payload: bytes) -> bytes:
    assert len(tag) == 4
    return tag + struct.pack(">I", 8 + len(payload)) + payload


def build_icns(icn_hash_32: bytes, ics_hash_16: bytes,
               icl4_32: bytes, ics4_16: bytes,
               icl8_32: bytes, ics8_16: bytes,
               px32: List[RGBA], px16: List[RGBA]) -> bytes:
    """Build a Mac OS 8.5 - 9.2.2 compatible 'icns' resource."""
    chunks = [
        pack_icns_chunk(b"ICN#", icn_hash_32),
        pack_icns_chunk(b"ics#", ics_hash_16),
        pack_icns_chunk(b"icl4", icl4_32),
        pack_icns_chunk(b"ics4", ics4_16),
        pack_icns_chunk(b"icl8", icl8_32),
        pack_icns_chunk(b"ics8", ics8_16),
        pack_icns_chunk(b"il32", pack_icns_rgb_rle(px32)),
        pack_icns_chunk(b"l8mk", bytes(p[3] for p in px32)),
        pack_icns_chunk(b"is32", pack_icns_rgb_rle(px16)),
        pack_icns_chunk(b"s8mk", bytes(p[3] for p in px16)),
    ]
    body = b"".join(chunks)
    return b"icns" + struct.pack(">I", 8 + len(body)) + body


def format_rez_hex(data: bytes, indent: str = "    ") -> str:
    lines = []
    for off in range(0, len(data), 16):
        chunk = data[off:off + 16]
        hex_str = " ".join(
            chunk[i:i + 2].hex().upper() for i in range(0, len(chunk), 2)
        )
        lines.append(f'{indent}$"{hex_str}"')
    return "\n".join(lines)


def write_png_rgba(path: str, width: int, height: int, rgba: bytes) -> None:
    """Write an uncompressed/zlib RGBA PNG using only Python stdlib."""
    def png_chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    raw = bytearray()
    stride = width * 4
    for y in range(height):
        raw.append(0)
        raw.extend(rgba[y * stride:(y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", ihdr)
        + png_chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + png_chunk(b"IEND", b"")
    )
    with open(path, "wb") as f:
        f.write(png)


def render_preview_sheet(out_png: str,
                         bw32: List[int], mask32: List[int],
                         i4_32: List[int], i8_32: List[int], px32: List[RGBA],
                         bw16: List[int], mask16: List[int],
                         i4_16: List[int], i8_16: List[int], px16: List[RGBA]) -> None:
    """Render a 4x zoomed visual comparison sheet (4 columns x 2 rows) on Classic Mac gray."""
    scale = 4
    pad = 16
    cell_w = 32 * scale
    cell_h = 32 * scale
    cols = 4
    rows = 2
    W = pad + cols * (cell_w + pad)
    H = pad + rows * (cell_h + pad)
    # Classic Mac Platinum desktop gray background (#C0C0C0)
    canvas = bytearray([0xC0, 0xC0, 0xC0, 0xFF] * (W * H))

    def blit(col: int, row: int, size: int, get_rgba):
        ox = pad + col * (cell_w + pad) + (cell_w - size * scale) // 2
        oy = pad + row * (cell_h + pad) + (cell_h - size * scale) // 2
        for y in range(size):
            for x in range(size):
                r, g, b, a = get_rgba(x, y)
                if a < 255:
                    # Alpha blend onto desktop gray #C0C0C0
                    r = (r * a + 0xC0 * (255 - a)) // 255
                    g = (g * a + 0xC0 * (255 - a)) // 255
                    b = (b * a + 0xC0 * (255 - a)) // 255
                for sy in range(scale):
                    for sx in range(scale):
                        pos = ((oy + y * scale + sy) * W + (ox + x * scale + sx)) * 4
                        canvas[pos:pos + 4] = bytes((r, g, b, 255))

    # Row 0: 32x32 (1-bit B&W, 4-bit 16-col, 8-bit 256-col, 32-bit RGBA)
    blit(0, 0, 32, lambda x, y: ((0, 0, 0, 255) if bw32[y * 32 + x] else (255, 255, 255, 255)) if mask32[y * 32 + x] else (0, 0, 0, 0))
    blit(1, 0, 32, lambda x, y: (*MAC_CLUT_4[i4_32[y * 32 + x]], 255) if mask32[y * 32 + x] else (0, 0, 0, 0))
    blit(2, 0, 32, lambda x, y: (*MAC_CLUT_8[i8_32[y * 32 + x]], 255) if mask32[y * 32 + x] else (0, 0, 0, 0))
    blit(3, 0, 32, lambda x, y: px32[y * 32 + x])

    # Row 1: 16x16 (1-bit B&W, 4-bit 16-col, 8-bit 256-col, 32-bit RGBA)
    blit(0, 1, 16, lambda x, y: ((0, 0, 0, 255) if bw16[y * 16 + x] else (255, 255, 255, 255)) if mask16[y * 16 + x] else (0, 0, 0, 0))
    blit(1, 1, 16, lambda x, y: (*MAC_CLUT_4[i4_16[y * 16 + x]], 255) if mask16[y * 16 + x] else (0, 0, 0, 0))
    blit(2, 1, 16, lambda x, y: (*MAC_CLUT_8[i8_16[y * 16 + x]], 255) if mask16[y * 16 + x] else (0, 0, 0, 0))
    blit(3, 1, 16, lambda x, y: px16[y * 16 + x])

    write_png_rgba(out_png, W, H, bytes(canvas))


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate Classic Mac OS icon resources (.r)")
    parser.add_argument("source_png", help="Source full-color PNG image (e.g. 1024x1024 with alpha)")
    parser.add_argument("output_r", help="Output Rez file path (e.g. src/mac/icons.r)")
    parser.add_argument("--bw", help="Optional dedicated B&W source PNG for 1-bit ICN#/ics#/ICON")
    parser.add_argument("--preview", help="Optional output path for 4x zoomed preview PNG")
    args = parser.parse_args()

    px32 = load_rgba_scaled(args.source_png, 32)
    px16 = load_rgba_scaled(args.source_png, 16)

    mask32 = build_1bit_mask(px32, 32)
    mask16 = build_1bit_mask(px16, 16)

    if args.bw:
        bw_px32 = load_rgba_scaled(args.bw, 32)
        bw_px16 = load_rgba_scaled(args.bw, 16)
        bw32 = build_1bit_bw_from_bw_source(bw_px32, mask32, 32)
        bw16 = build_1bit_bw_from_bw_source(bw_px16, mask16, 16)
    else:
        bw32 = build_1bit_bw(px32, mask32, 32)
        bw16 = build_1bit_bw(px16, mask16, 16)

    i4_32 = quantize_indexed(px32, mask32, 32, MAC_CLUT_4, dither=False, boost_cyan_idx=7)
    i4_16 = quantize_indexed(px16, mask16, 16, MAC_CLUT_4, dither=False, boost_cyan_idx=7)

    i8_32 = quantize_indexed(px32, mask32, 32, MAC_CLUT_8, dither=False)
    i8_16 = quantize_indexed(px16, mask16, 16, MAC_CLUT_8, dither=False)

    icon_32 = pack_1bit(bw32, 32)
    icn_hash_32 = icon_32 + pack_1bit(mask32, 32)
    ics_hash_16 = pack_1bit(bw16, 16) + pack_1bit(mask16, 16)
    icl4_32 = pack_4bit(i4_32)
    ics4_16 = pack_4bit(i4_16)
    icl8_32 = bytes(i8_32)
    ics8_16 = bytes(i8_16)
    icns_data = build_icns(icn_hash_32, ics_hash_16, icl4_32, ics4_16, icl8_32, ics8_16, px32, px16)

    # Signature resource 'DKLM' (0): Pascal string
    sig_str = b"DKST LLM Chat 1.0"
    sig_bytes = bytes([len(sig_str)]) + sig_str

    # FREF (128): 'APPL', local icon ID 0, empty filename ""
    fref_bytes = b"APPL" + struct.pack(">H", 0) + b"\x00"

    # BNDL (128): owner 'DKLM', owner ID 0, 2 types ('ICN#' & 'FREF')
    bndl_bytes = (
        b"DKLM"
        + struct.pack(">H", 0)      # owner resource ID
        + struct.pack(">H", 1)      # number of types - 1 (2 types -> 1)
        + b"ICN#" + struct.pack(">HHH", 0, 0, 128)  # count-1=0, local 0 -> res 128
        + b"FREF" + struct.pack(">HHH", 0, 0, 128)  # count-1=0, local 0 -> res 128
    )

    rez_content = f"""/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 *
 * Auto-generated by scripts/generate_icons.py
 * Classic Mac OS Icon Family: System 7.0 (1-bit B&W) -> Mac OS 9.2.2 (32-bit icns)
 */

/* Application signature & Finder Bundle */
data 'DKLM' (0, "Owner resource") {{
{format_rez_hex(sig_bytes)}
}};

data 'FREF' (128, purgeable) {{
{format_rez_hex(fref_bytes)}
}};

data 'BNDL' (128, purgeable) {{
{format_rez_hex(bndl_bytes)}
}};

/* 32x32 1-bit B&W Icon (for About dialog / legacy) */
data 'ICON' (128, purgeable) {{
{format_rez_hex(icon_32)}
}};

/* 32x32 1-bit B&W Icon + Mask (System 6 / System 7.0+) */
data 'ICN#' (128, purgeable) {{
{format_rez_hex(icn_hash_32)}
}};

/* 16x16 1-bit B&W Small Icon + Mask (System 7.0+) */
data 'ics#' (128, purgeable) {{
{format_rez_hex(ics_hash_16)}
}};

/* 32x32 4-bit 16-Color Icon (System 7.0+) */
data 'icl4' (128, purgeable) {{
{format_rez_hex(icl4_32)}
}};

/* 16x16 4-bit 16-Color Small Icon (System 7.0+) */
data 'ics4' (128, purgeable) {{
{format_rez_hex(ics4_16)}
}};

/* 32x32 8-bit 256-Color Icon (System 7.0 - Mac OS 8.1) */
data 'icl8' (128, purgeable) {{
{format_rez_hex(icl8_32)}
}};

/* 16x16 8-bit 256-Color Small Icon (System 7.0 - Mac OS 8.1) */
data 'ics8' (128, purgeable) {{
{format_rez_hex(ics8_16)}
}};

/* 32-bit True Color + 8-bit Alpha Icon Family (Mac OS 8.5 - Mac OS 9.2.2) */
data 'icns' (128, purgeable) {{
{format_rez_hex(icns_data)}
}};
"""

    os.makedirs(os.path.dirname(os.path.abspath(args.output_r)), exist_ok=True)
    with open(args.output_r, "w", encoding="utf-8") as f:
        f.write(rez_content)

    if args.preview:
        render_preview_sheet(
            args.preview,
            bw32, mask32, i4_32, i8_32, px32,
            bw16, mask16, i4_16, i8_16, px16,
        )

    print(f"Generated {args.output_r} (ICN#={len(icn_hash_32)}B, ics#={len(ics_hash_16)}B, "
          f"icl4={len(icl4_32)}B, ics4={len(ics4_16)}B, icl8={len(icl8_32)}B, "
          f"ics8={len(ics8_16)}B, icns={len(icns_data)}B)")


if __name__ == "__main__":
    main()
