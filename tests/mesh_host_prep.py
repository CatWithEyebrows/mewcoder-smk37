#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The whole Mewcoder Mesh firmware (firmware/src/felucca.c, every file it includes) on the host, for tests/mesh_ui_test.c.

python3 tests/mesh_host_prep.py OUT
copies firmware/src and firmware/hal into OUT/src and OUT/hal with two changes, so the firmware's own code compiles and
runs on a PC unchanged otherwise:
  - every register access, a cast of an address to a volatile pointer ((volatile uint32_t *)0x10804u, ... (FM1_PORT(p)
    + r)), goes through host_io(), a sparse RAM the test owns (tests/mesh_ui_test.c);
  - every __asm__ (cli, sti, csync, the stack registers) becomes nothing.
then puts tests/mesh_host/*.h over the HAL's: the LCD (an ST7789 the test reads back), the flash (a RAM image), the XIP
window, the clock. Nothing under firmware/ changes."""
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CAST = re.compile(r"\(\s*volatile\s+(?:const\s+)?([A-Za-z0-9_]+)\s*\*\s*\)\s*")
ASM = re.compile(r"__asm__\s*(?:volatile\s*)?\(")
ASM_OUT = re.compile(r'"=&?r"\s*\(\s*([A-Za-z_][A-Za-z0-9_.\->\[\]]*)\s*\)')


def group(s, i):
    """the balanced (...) starting at s[i] == '(': its end"""
    d = 0
    for j in range(i, len(s)):
        if s[j] == "(":
            d += 1
        elif s[j] == ")":
            d -= 1
            if d == 0:
                return j + 1
    raise ValueError("unbalanced")


def regs(s):
    out, i = [], 0
    for m in CAST.finditer(s):
        if m.start() < i:
            continue
        j = m.end()
        if s.startswith("0x", j) or s.startswith("0X", j):
            k = j
            while k < len(s) and (s[k].isalnum()):
                k += 1
        elif j < len(s) and s[j] == "(" and "&" not in s[j:group(s, j)][:2]:
            k = group(s, j)
        else:
            continue
        out.append(s[i:m.start()])
        out.append("(volatile %s *)host_io((uint32_t)(%s))" % (m.group(1), s[j:k]))
        i = k
    out.append(s[i:])
    return "".join(out)


def noasm(s):
    out, i = [], 0
    while True:
        m = ASM.search(s, i)
        if not m:
            out.append(s[i:])
            return "".join(out)
        out.append(s[i:m.start()])
        j = group(s, m.end() - 1)
        outs = ASM_OUT.findall(s[m.start():j])        # (an output: zeroed, never left uninitialised, which -O1
        out.append("((void)0)" if not outs else "(" + ", ".join("(%s) = 0" % o for o in outs) + ")")   # turns into traps)
        i = j


def main():
    out = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build/meshhost")
    for sub in ("src", "hal"):
        d = out / sub
        if d.exists():
            shutil.rmtree(d)
        d.mkdir(parents=True)
        for f in (ROOT / "firmware" / sub).iterdir():
            if f.suffix in (".c", ".h"):
                (d / f.name).write_text(noasm(regs(f.read_text(encoding="utf-8"))), encoding="utf-8")
    for f in (ROOT / "tests" / "mesh_host").glob("*.h"):
        shutil.copy(f, out / "hal" / f.name)
    print("mesh host sources:", out)


if __name__ == "__main__":
    main()
