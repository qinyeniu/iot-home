#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Syntax-check gateway sources: extract flags via regex, use response file for flags, pass source separately."""
import json
import os
import re
import subprocess

ROOT = r"C:\Users\HJB\Documents\iot-home"
DB = os.path.join(ROOT, "firmware", "gateway", "build", "compile_commands.json")
WORK = os.path.join(ROOT, "tools", "_syntax_tmp")
os.makedirs(WORK, exist_ok=True)

TARGETS = [
    os.path.join(ROOT, "firmware", "gateway", "main", "main.c"),
    os.path.join(ROOT, "firmware", "gateway", "main", "rf_power_controller.c"),
]

def extract_flags(cmd):
    m = re.match(r'^\s*("[^"]+"|[^\s]+)', cmd)
    compiler = m.group(1).strip('"') if m else None
    pattern = re.compile(
        r'(?P<opt>-D[^\s]+|-I[^\s]+|-U[^\s]+|-isystem(?:\s+[^\s]+)?|-include\s+[^\s]+|-idirafter\s+[^\s]+|-iquote\s+[^\s]+)'
    )
    flags = [f.strip('"') for f in pattern.findall(cmd)]
    return compiler, flags

def main():
    with open(DB, "r", encoding="utf-8") as f:
        entries = json.load(f)

    for target in TARGETS:
        found = False
        for e in entries:
            file_path = e.get("file", "")
            if os.path.normcase(os.path.normpath(file_path)) == os.path.normcase(os.path.normpath(target)):
                found = True
                cmd = e.get("command")
                if not cmd:
                    print("NO command for", target)
                    continue
                compiler, flags = extract_flags(cmd)
                if not compiler or not os.path.exists(compiler):
                    print("COMPILER NOT FOUND:", repr(compiler))
                    print("raw cmd head:", cmd[:200])
                    continue
                flags.append("-fsyntax-only")
                base = os.path.basename(target).replace(".c", "")
                resp = os.path.join(WORK, "flags_" + base + ".rsp")
                with open(resp, "w", encoding="utf-8") as rf:
                    for fl in flags:
                        rf.write(fl + "\n")
                print("=" * 80)
                print("SYNTAX CHECK:", target)
                print("compiler:", compiler)
                print("flags count:", len(flags))
                r = subprocess.run([compiler, "@" + resp, target],
                                   cwd=e.get("directory", ROOT),
                                   capture_output=True, text=True)
                print("RETURN CODE:", r.returncode)
                if r.stdout.strip():
                    print("--- STDOUT ---")
                    print(r.stdout[-4000:])
                if r.stderr.strip():
                    print("--- STDERR ---")
                    print(r.stderr[-10000:])
                if r.returncode == 0:
                    print("RESULT: PASS")
                else:
                    print("RESULT: FAIL")
                break
        if not found:
            print("TARGET NOT FOUND:", target)

if __name__ == "__main__":
    main()
