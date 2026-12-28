#!/usr/bin/env bash
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
cd "$here/../../platform/R5.221"

: "${JOBS:=8}"

# Override the toolchain location with ARM_BINPATH=/path/to/arm-none-eabi/bin
# (and HOST_CC / READELF if needed).  Only the main firmware and its symbol
# file are built here; optional modules are outside the R5 2.2.1 build.
make_args=()
[ -n "${ARM_BINPATH:-}" ] && make_args+=("ARM_BINPATH=$ARM_BINPATH")
[ -n "${HOST_CC:-}" ] && make_args+=("HOST_CC=$HOST_CC")
[ -n "${READELF:-}" ] && make_args+=("READELF=$READELF")

make -j"$JOBS" "${make_args[@]}" "$@" build/autoexec.bin build/R5_221.sym
