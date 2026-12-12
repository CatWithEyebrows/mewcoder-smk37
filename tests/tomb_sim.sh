#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# TOMB's gate (firmware/src/smk_tomb.h): (1) built for the target (pi32v2, the firmware's flags) it calls nothing, so
# no 64-bit divide (the pi32v2 link has none: smk_cem.h) and no helper slipped in; (2) the host checks and previews
# (tests/tomb_sim.c: DIR/*.wav, DIR/*.svg). From the repo root, after ./build.sh (build/gen):
#   sh tests/tomb_sim.sh [DIR]      (default build/tomb)
set -eu
cd "$(dirname "$0")/.."
DIR="${1:-build/tomb}"
OUT=build/host
mkdir -p "$DIR" "$OUT"
TC="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
if [ -x "$TC/pi32v2/bin/clang" ]; then
    "$TC/pi32v2/bin/clang" -target pi32v2 -Os -ffunction-sections -fno-builtin -Wall -Werror -Wno-unused-function \
        -DBOARD_SMK37=1 -Ifirmware/hal -Ifirmware/src -Ibuild/gen -c tests/tomb_target.c -o "$OUT/tomb_target.o"
    und=$("$TC/pi32v2/bin/nm" -u "$OUT/tomb_target.o")
    if [ -n "$und" ]; then
        echo "tomb: the target build calls out (a 64-bit divide? the pi32v2 link has none):"; echo "$und"
        echo "tomb: FAIL"; exit 1
    fi
    size=$(printf "%d" "0x$("$TC/pi32v2/bin/nm" -S "$OUT/tomb_target.o" | awk '$4=="tomb_target_state"{print $2}')")
    echo "tomb: target build (pi32v2 -Os): no calls out, no 64-bit divide; RAM ${size} B an instance  ok"
else
    echo "tomb: no JieLi toolchain in $TC: the target check skipped"
fi
${CC:-cc} -O2 -Wall -Wextra -Wno-unused-function -Ibuild/gen -o "$OUT/tomb_sim" tests/tomb_sim.c -lm
"$OUT/tomb_sim" "$DIR"
