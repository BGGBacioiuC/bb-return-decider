"""Optional end-to-end checks against an already built BusyCoq verify tree."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/rocq"
BUSY = Path(sys.argv[1]).resolve(strict=True)
FLAGS = ["-Q", BUSY, "BusyCoq", "-Q", BUSY / "BigInt", "BigInt"]
COQC = os.environ.get("COQC", "coqc")
COQCHK = os.environ.get("COQCHK", "coqchk")


def call(*args, fail=False):
    r = subprocess.run(list(map(str, args)), text=True, capture_output=True, cwd=OUT, timeout=600)
    if (r.returncode != 0) != fail:
        raise AssertionError((args, r.returncode, r.stdout[-500:], r.stderr[-1000:]))
    return r.stdout + r.stderr


with tempfile.TemporaryDirectory() as work:
    for label, rows in (("BusyGrowth", "0RB1LA_1LA1RB"), ("BusyMirror", "0LB1RA_1RA1LB")):
        table = rows + "_------_------_------_------"
        cert = Path(work) / label
        call(ROOT/"build/search", table, "-o", cert)
        call(ROOT/"build/check", cert, table)
        src = call(sys.executable, ROOT/"tools/to_rocq.py", cert, table, "--busycoq")
        path = OUT / (label + ".v")
        path.write_text(src)
        log = call(COQC, "-q", *FLAGS, path.name)
        assert log.count("Closed under the global context") == 3, log
        if label == "BusyGrowth":
            # Keep the source proof intact. Change only the BusyCoq target
            # to a machine that halts on its first instruction.
            wrong = src.replace('TM_from_str "0RB', 'TM_from_str "---')
            assert wrong != src
            (OUT/"WrongTarget.v").write_text(wrong)
            failure = call(COQC, "-q", *FLAGS, "WrongTarget.v", fail=True)
            assert "Error:" in failure and "Closed under the global context" in failure, failure
            call(sys.executable, ROOT/"tools/to_rocq.py", cert, table,
                 "--busycoq", "--rules-only", fail=True)
        print(label, "passed")
    call(COQCHK, "-silent", *FLAGS, "BusyGrowth", "BusyMirror")
print("BusyCoq bridge, rejection test and coqchk passed.")
