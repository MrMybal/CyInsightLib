"""Compare disabled probe machine instructions with the uninstrumented baseline.
Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
Requires development tools only; never used by the library or its consumers.
"""
import argparse
import json
import re
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("object", type=Path)
parser.add_argument("--objdump", default="llvm-objdump")
parser.add_argument("--nm", default="llvm-nm")
args = parser.parse_args()
assembly = subprocess.check_output(
    [args.objdump, "-d", "--no-show-raw-insn", str(args.object)], text=True
)
symbols = subprocess.check_output([args.nm, "--undefined-only", str(args.object)], text=True)
functions = {}
current = None
origin = 0
for line in assembly.splitlines():
    header = re.match(r"^([0-9a-fA-F]+) <([^>]+)>:", line)
    if header:
        name = header[2]
        current = name if name.startswith("CyBench") else None
        origin = int(header[1], 16)
        if current:
            functions[current] = []
        continue
    instruction = re.match(r"^\s*[0-9a-fA-F]+:\s+(.+)$", line)
    if not current or not instruction:
        continue
    text = instruction[1].split("#", 1)[0].strip()
    if not text or re.match(r"(?:nop\w*|int3|data16|cs\s+nop)\b", text):
        continue
    text = re.sub(
        r"(?:0x)?([0-9a-fA-F]+)\s+<[^>]+>",
        lambda match: "target:" + str(int(match[1], 16) - origin),
        text,
    )
    functions[current].append(re.sub(r"\s+", " ", text))

baseline = functions.get("CyBenchBaseline")
if not baseline:
    raise SystemExit("Baseline symbol not found; compare an unstripped x86-64 object file")
probes = ["CyBenchScope", "CyBenchExplicit", "CyBenchTrackSwitch", "CyBenchMarker",
          "CyBenchCounter", "CyBenchLog"]
results = {name: functions.get(name) == baseline for name in probes}
runtime_references = bool(re.search(r"_ZN3cyi|@cyi@@", symbols))
raw = args.object.read_bytes()
metadata = any(text in raw for text in [b"benchmark counter", b"fixed short message",
                                         b"bench explicit", b"bench coroutine"])
print(json.dumps({
    "object": str(args.object), "identical_to_baseline": results,
    "runtime_references": runtime_references, "instrumentation_metadata": metadata,
    "baseline_instruction_count": len(baseline),
}, indent=2))
if not all(results.values()) or runtime_references or metadata:
    raise SystemExit(1)
