"""Compile machine-specific theorems from small BRD1 proposals and longer return examples."""
from pathlib import Path
import subprocess
import sys
import tempfile
import os

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT/"build/rocq"
coqc = os.environ.get("COQC", "coqc")
coqchk = os.environ.get("COQCHK", "coqchk")


def call(*args, fail=False):
    r = subprocess.run(list(map(str, args)), text=True, capture_output=True, cwd=OUT, timeout=180)
    if (r.returncode != 0) != fail:
        raise AssertionError((args, r.returncode, r.stdout[-500:], r.stderr[-1000:]))
    return r.stdout + r.stderr


def export(f, table, *opts, fail=False):
    return call(sys.executable, ROOT/"tools/to_rocq.py", f, table, *opts, fail=fail)


def compile_file(name, source, fail=False):
    path = OUT/(name+".v")
    path.write_text(source)
    result = call(coqc, "-q", path.name, fail=fail)
    if fail:
        assert "Unable to unify" in result, result
    else:
        assert "Closed under the global context" in result, result
        print(name, "passed")


with tempfile.TemporaryDirectory() as work:
    cases = {"Grow": "0RB1LA_1LA1RB", "Mirror": "0LB1RA_1RA1LB",
             "Translate": "1RB1RA_1LA1RZ", "Stationary": "1RB0RB_0LAHHH"}
    for kind, table in cases.items():
        cert = Path(work)/kind
        call(ROOT/"build/search", table, "-o", cert)
        report = call(ROOT/"build/check", cert, table, "--show-loop")
        frame = Path(work)/(kind+".loop")
        frame.write_text(report.splitlines()[1]+"\n")
        conditional = export(cert, table, "--loop-from", frame)
        assert "Theorem nonhalt_if_reached : reaches_frame ->" in conditional
        assert "Theorem nonhalt :" not in conditional
        compile_file(kind+"Loop", conditional)
        src = export(cert, table)
        compile_file(kind, src)
        if kind == "Grow":
            compile_file("BulkOnly", export(cert, table, "--rules-only"))
            assert frame.read_text() == "BRL1 "+table+" R 8 1 A - 5 0\n"
            frame.write_text("BRL1 "+table+" R 8 1 A - 4 0\n")
            compile_file("BelowGuard", export(cert, table, "--loop-from", frame), fail=True)
            frame.write_text("BRL1 "+table+" R 7 1 A - 5 0\n")
            export(cert, table, "--loop-from", frame, fail=True)
            export(cert, table, "--busycoq", fail=True)
            export(cert, "0RB1LA_0LA1RB", fail=True)
            # Changing the machine in both the declared and proved tables
            # to halt from the start must fail in the kernel.
            compile_file("WrongMachine", src.replace(table, "---1LA_1LA1RB"), fail=True)
            # A zero length snapshot is insufficient even when both endpoint
            # strings agree. The finite left interpreter must reject a read.
            bad = Path(work)/"short"
            words = cert.read_text().split()
            words[10] = "0"
            bad.write_text(" ".join(words))
            export(bad, table, fail=True)
            short = src.replace(" 1 true).", " 0 true).")
            assert short != src
            compile_file("HiddenRead", short, fail=True)
    pair = []
    for row in ("231", "254"):
        examples = ROOT/"examples"
        table = (examples/(row+".tm")).read_text().strip()
        result = export(examples/"returns"/(row+".brd"), table, "--loop-from",
                        examples/"returns"/(row+".loop"), "--fuel", "8192")
        assert "Theorem nonhalt_if_reached : reaches_frame ->" in result
        assert "Theorem nonhalt :" not in result
        name = "Pair"+row
        compile_file(name, result)
        pair.append(name)
    call(coqchk, "-silent", *cases, "BulkOnly", *(x+"Loop" for x in cases), *pair)
print("Standalone proofs, rejection tests and coqchk passed.")
