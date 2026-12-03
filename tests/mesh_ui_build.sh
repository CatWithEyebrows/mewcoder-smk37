#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# builds tests/mesh_ui_test.c: CC (default cc) OUT (default build/host)
set -e
CC=${CC:-cc}
OUT=${1:-build/host}
python3 tests/mesh_host_prep.py "$OUT/meshhost" >/dev/null
$CC -O1 -w -fwrapv -fno-strict-aliasing -DBOARD_SMK37=1 -DFELUCCA_CDC=1 -DFELUCCA_CDC_ON=1 -DSMK_UAC_IN_PROBE=1 \
    -DSMK_VOC_LEAN=1 -DFELUCCA_SLICE=1 -DSMK_HARM_BUILD=1 -DSMK_MESH_BUILD=1 '-DFELUCCA_ID="SMK-37 Elite_900"' \
    '-DSMK_MODEL="SMK-37 Elite"' '-DSMK_BUILD_ID="host"' $MESH_CFLAGS \
    -I"$OUT/meshhost/hal" -I"$OUT/meshhost/src" -Ibuild/gen -o "$OUT/mesh_ui_test" tests/mesh_ui_test.c -lm
