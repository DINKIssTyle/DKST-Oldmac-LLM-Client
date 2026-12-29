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

if [[ -x "${REZ_BIN}" ]]; then
    # Combine 68k CODE resources + PPC cfrg resource + PPC PEF data fork into a true Fat Binary
    "${REZ_BIN}" \
        -I "${RETRO68_ROOT}/universal/RIncludes" \
        --data "${ROOT_DIR}/build-ppc/DKST_OldMac_LLM.pef" \
        --copy "${ROOT_DIR}/build-68k/DKST_OldMac_LLM.bin" \
        --copy "${ROOT_DIR}/build-ppc/DKST_OldMac_LLM.bin" \
        -o "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_Fat.bin" \
        -t APPL -c DKLM

    if [[ -x "${HFORMAT_BIN}" && -x "${HMOUNT_BIN}" && -x "${HCOPY_BIN}" ]]; then
        dd if=/dev/zero of="${ROOT_DIR}/build-fat/DKST_OldMac_LLM_Fat.dsk" bs=1024 count=1440 status=none
        "${HFORMAT_BIN}" -l "DKST OldMac LLM" "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_Fat.dsk" >/dev/null
        "${HMOUNT_BIN}" "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_Fat.dsk" >/dev/null
        "${HCOPY_BIN}" -m "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_Fat.bin" ":DKST OldMac LLM"
        "${HUMOUNT_BIN}" >/dev/null 2>&1 || true
    fi
fi

cp -f "${ROOT_DIR}/build-68k/DKST_OldMac_LLM.bin" "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_68k.bin" 2>/dev/null || true
cp -f "${ROOT_DIR}/build-68k/DKST_OldMac_LLM.dsk" "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_68k.dsk" 2>/dev/null || true
cp -f "${ROOT_DIR}/build-ppc/DKST_OldMac_LLM.bin" "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_PPC.bin" 2>/dev/null || true
cp -f "${ROOT_DIR}/build-ppc/DKST_OldMac_LLM.dsk" "${ROOT_DIR}/build-fat/DKST_OldMac_LLM_PPC.dsk" 2>/dev/null || true

echo "==> Build complete. Artifacts in ${ROOT_DIR}/build-fat/"
ls -lh "${ROOT_DIR}/build-fat/"
