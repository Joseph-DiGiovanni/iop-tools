#!/usr/bin/env python3
"""Run the tests of tests/cases.txt.

    run.py --bin DIR [--exe SUFFIX] [--record] [NAME...]

A line of cases.txt is "NAME: PROGRAM ARGUMENT...", run in a scratch
directory with a copy of the files of tests/in.  tests/expected/NAME/log
holds the expected exit status, standard output and standard error, and
the other files of tests/expected/NAME the files the program is to write.
A test passes when all are identical.

--record writes the expected results instead, with the programs in DIR.
"""

import argparse
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def run(program, args, scratch):
    """The log of a run and the files it wrote."""
    shutil.copytree(HERE / "in", scratch)
    before = {p.name: p.read_bytes() for p in scratch.iterdir()}
    r = subprocess.run([program.name.removesuffix(".exe")] + args, executable=str(program),
                       cwd=scratch, stdin=subprocess.DEVNULL, capture_output=True)
    log = b"exit %d\n--- output\n%s--- messages\n%s" % (r.returncode, r.stdout, r.stderr)
    files = {p.name: p.read_bytes() for p in sorted(scratch.iterdir())
             if before.get(p.name) != p.read_bytes()}
    return {"log": log.replace(b"\r\n", b"\n"), **files}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", type=Path, required=True)
    ap.add_argument("--exe", default="")
    ap.add_argument("--record", action="store_true")
    ap.add_argument("names", nargs="*")
    opt = ap.parse_args()

    failed = count = 0
    for line in (HERE / "cases.txt").read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        name, command = line.split(": ", 1)
        if opt.names and name not in opt.names:
            continue
        words = shlex.split(command)
        with tempfile.TemporaryDirectory() as tmp:
            got = run((opt.bin / (words[0] + opt.exe)).resolve(), words[1:], Path(tmp) / "t")
        want_dir = HERE / "expected" / name
        count += 1
        if opt.record:
            shutil.rmtree(want_dir, ignore_errors=True)
            want_dir.mkdir(parents=True)
            for f, data in got.items():
                (want_dir / f).write_bytes(data)
            continue
        want = {p.name: p.read_bytes() for p in want_dir.iterdir()} if want_dir.is_dir() else {}
        bad = [f for f in sorted(set(want) | set(got)) if want.get(f) != got.get(f)]
        if bad:
            failed += 1
            print(f"FAIL {name}: {', '.join(bad)}")
    print(f"{count} recorded" if opt.record else f"{count - failed} of {count} tests passed")
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
