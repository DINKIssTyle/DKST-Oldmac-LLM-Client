#!/usr/bin/env bash
# Created by DINKIssTyle on 2026.
# Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
#
# Builds 68k, PowerPC, and combined Fat Binary targets using Retro68.
# Usage:
#   RETRO68_ROOT=/path/to/Retro68-build/toolchain ./scripts/build_fat.sh

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
RETRO68_ROOT="${RETRO68_ROOT:-/opt/Retro68/toolchain}"

TC_68K="${RETRO68_ROOT}/m68k-apple-macos/cmake/retro68.toolchain.cmake"
TC_PPC="${RETRO68_ROOT}/powerpc-apple-macos/cmake/retroppc.toolchain.cmake"

if [[ ! -f "${TC_68K}" ]] || [[ ! -f "${TC_PPC}" ]]; then
    echo "Error: Retro68 toolchains not found under ${RETRO68_ROOT}"
    echo "Set RETRO68_ROOT to your Retro68 toolchain directory."
    exit 1
fi

echo "==> Building 68k target..."
cmake -S "${ROOT_DIR}" -B "${ROOT_DIR}/build-68k" \
    -DCMAKE_TOOLCHAIN_FILE="${TC_68K}" \
    -DCMAKE_BUILD_TYPE=Release
cmake --build "${ROOT_DIR}/build-68k" -j

echo "==> Building PowerPC target..."
cmake -S "${ROOT_DIR}" -B "${ROOT_DIR}/build-ppc" \
    -DCMAKE_TOOLCHAIN_FILE="${TC_PPC}" \
    -DCMAKE_BUILD_TYPE=Release
cmake --build "${ROOT_DIR}/build-ppc" -j

echo "==> Creating Fat Binary (68k + PowerPC)..."
mkdir -p "${ROOT_DIR}/build-fat"

REZ_BIN="${RETRO68_ROOT}/bin/Rez"
HFORMAT_BIN="${RETRO68_ROOT}/bin/hformat"
HMOUNT_BIN="${RETRO68_ROOT}/bin/hmount"
HCOPY_BIN="${RETRO68_ROOT}/bin/hcopy"
HUMOUNT_BIN="${RETRO68_ROOT}/bin/humount"

# Set MacBinary II Finder kHasBundle (0x2000 -> byte 73 |= 0x20) and recalculate CRC-16/XMODEM
set_macbinary_bundle_flag() {
    local bin_file="$1"
    [[ -f "${bin_file}" ]] || return 0
    python3 - "${bin_file}" <<'PYEOF'
import struct, sys
path = sys.argv[1]
with open(path, "r+b") as f:
    hdr = bytearray(f.read(128))
    if len(hdr) < 128:
        sys.exit(0)
    hdr[73] |= 0x20  # kHasBundle (0x2000 in 16-bit fdFlags)
    crc = 0
    for b in hdr[:124]:
        crc ^= (b << 8)
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else ((crc << 1) & 0xFFFF)
    struct.pack_into(">H", hdr, 124, crc)
    f.seek(0)
    f.write(hdr)
PYEOF
}

make_hfs_dsk() {
    local bin_file="$1"
    local dsk_file="$2"
    local size_kb="$3"
    if [[ -x "${HFORMAT_BIN}" && -x "${HMOUNT_BIN}" && -x "${HCOPY_BIN}" && -f "${bin_file}" ]]; then
        dd if=/dev/zero of="${dsk_file}" bs=1024 count="${size_kb}" status=none
        "${HFORMAT_BIN}" -l "DKST LLM Chat for Macintosh" "${dsk_file}" >/dev/null
        "${HMOUNT_BIN}" "${dsk_file}" >/dev/null
        "${HCOPY_BIN}" -m "${bin_file}" ":DKST LLM Chat for Macintosh"
        "${HUMOUNT_BIN}" >/dev/null 2>&1 || true
    fi
}

if [[ -x "${REZ_BIN}" ]]; then
    # Combine 68k CODE resources + PPC cfrg resource + PPC PEF data fork into a true Fat Binary
    "${REZ_BIN}" \
        -I "${RETRO68_ROOT}/universal/RIncludes" \
        --data "${ROOT_DIR}/build-ppc/DKST_LLM_Chat_for_Macintosh.pef" \
        --copy "${ROOT_DIR}/build-68k/DKST_LLM_Chat_for_Macintosh.bin" \
        --copy "${ROOT_DIR}/build-ppc/DKST_LLM_Chat_for_Macintosh.bin" \
        -o "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_Fat.bin" \
        -t APPL -c DKLM

    set_macbinary_bundle_flag "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_Fat.bin"
    make_hfs_dsk "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_Fat.bin" \
                 "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_Fat.dsk" 1440
fi

cp -f "${ROOT_DIR}/build-68k/DKST_LLM_Chat_for_Macintosh.bin" "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_68k.bin" 2>/dev/null || true
set_macbinary_bundle_flag "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_68k.bin"
make_hfs_dsk "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_68k.bin" \
             "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_68k.dsk" 800

cp -f "${ROOT_DIR}/build-ppc/DKST_LLM_Chat_for_Macintosh.bin" "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_PPC.bin" 2>/dev/null || true
set_macbinary_bundle_flag "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_PPC.bin"
make_hfs_dsk "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_PPC.bin" \
             "${ROOT_DIR}/build-fat/DKST_LLM_Chat_for_Macintosh_PPC.dsk" 800

echo "==> Build complete. Artifacts in ${ROOT_DIR}/build-fat/"
ls -lh "${ROOT_DIR}/build-fat/"
