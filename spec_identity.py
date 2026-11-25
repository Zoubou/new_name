#!/usr/bin/env python3
"""spec_identity.py <stats_last.txt> [...]  - sanity check of one (or more) ACE runs.

For every register class it prints
   ACE ticks x bits   vs   totalAceValue + refundedAceValue + maskSavedAceValue
(they must be EQUAL on x86), plus the four AVF variants and the measured window
(simTicks, simInsts).  Reads any prefix (system.cpu / system.switch_cpus)."""
import re
import sys
from collections import defaultdict


def load(path):
    v = defaultdict(dict)  # v[stat][class] = value
    top = {}
    for line in open(path, errors="replace"):
        m = re.match(r"^(\S+)\s+([-+0-9.eEnaif]+)\b", line)
        if not m:
            continue
        name, val = m.group(1), m.group(2)
        try:
            x = float(val)
        except ValueError:
            continue
        k = re.match(r"^.*\.regFile\.(\w+)::(\w+)$", name)
        if k:
            v[k.group(1)][k.group(2)] = x
        elif name in ("simTicks", "simInsts", "simSeconds"):
            top[name] = x
    return v, top


for path in sys.argv[1:]:
    v, top = load(path)
    print(f"== {path}")
    print(
        f"   window: simTicks={top.get('simTicks')}  simInsts={top.get('simInsts')}"
    )
    for c in ("Int", "Float", "Vec", "CC"):
        if c not in v.get("totalAceValue", {}):
            continue
        ticks, bits = v["totalAceTicks"].get(c, 0), v["numBits"].get(c, 0)
        lhs = ticks * bits
        rhs = sum(
            v[s].get(c, 0)
            for s in ("totalAceValue", "refundedAceValue", "maskSavedAceValue")
        )
        diff = (rhs - lhs) / lhs * 100 if lhs else float("nan")
        avf = {
            s: v[s].get(c)
            for s in ("AVFLifetimeOnly", "AVFNoDead", "AVFNoMask", "AVF")
        }
        print(
            f"   {c:5s} ticks*bits={lhs:.6g}  total+refund+mask={rhs:.6g}  diff={diff:+.4f}%   "
            f"AVF life/+mask/+dead/both = "
            + " / ".join(
                f"{x:.4f}" if x is not None else "-" for x in avf.values()
            )
        )
        if abs(diff) > 0.001:
            print(
                f"   !! {c}: identity broken - do not trust this run until explained"
            )
        if any(x is not None and (x > 1 or x < 0) for x in avf.values()):
            print(
                f"   !! {c}: AVF outside [0,1] - check the register state at restore"
            )
