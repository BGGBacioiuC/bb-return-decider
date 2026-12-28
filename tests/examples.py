"""Quick finite tests of each rule, with opt-in long replay and rediscovery."""
import argparse
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT/"examples"


def word(s):
    return "" if s == "-" else s


def excursion(machine, side, q, inp, next_q, out):
    """Use only the original table and a materialized word, one step at a time."""
    tape = list(inp)
    x = 0
    for steps in range(1, 2000001):
        if x == len(tape):
            tape.append("0")
        start = 7*(ord(q)-65) + 3*int(tape[x])
        write, move, q = machine[start:start+3]
        assert move in "LR" and q != "Z"
        tape[x] = write
        x += 1 if move == side else -1
        if x < 0:
            assert q == next_q
            assert "".join(tape).rstrip("0") == out.rstrip("0")
            return steps
    raise AssertionError("bounded materialization exceeded its step limit")


def sample_rules(name, table, cert, frame):
    head, interval, count, *rows = cert.read_text().splitlines()
    version, tm, side, boot, unit, tail, cap, k = head.split()
    assert version == "BRD1" and tm == table and side in ("R", "L")
    assert len(rows) == int(count)
    pre, loop, width, gain, shift, t0, t1 = map(int, interval.split())
    assert loop > 0 and t1 > t0 and 0 <= shift <= loop
    data = frame.read_text().split()
    assert data[:5] == ["BRL1", tm, side, str(pre), str(loop)]
    assert len(data) == 9 and len(data[8]) == width
    tail = word(tail)
    tested = 0
    for row in rows:
        kind, q, cap, threshold, *output = row.split()
        assert kind in ("X", "R", "P", "S")
        if kind in ("P", "S"):
            assert not output
            continue
        next_q, newcap, blocks = output[-3:]
        timings = {}
        for extra in ((0, 1, 2, 17, 103) if kind == "R" else (0,)):
            start = word(cap) + unit*(int(threshold)+extra) + tail
            finish = word(newcap) + unit*(int(blocks)+extra) + tail
            timings[extra] = excursion(tm, side, q, start, next_q, finish)
            tested += 1
        if kind == "R":
            delta = timings[1]-timings[0]
            assert all(t == timings[0]+extra*delta for extra, t in timings.items())
    print(f"{name}: {tested} finite right excursions matched", flush=True)
    return pre+loop


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--replay", action="store_true", help="recheck all events from blank")
    parser.add_argument("--rediscover", action="store_true", help="rerun search from the table")
    parser.add_argument("names", nargs="*", help="example names (default all bundled certificates)")
    a = parser.parse_args()
    names = a.names or [p.stem for p in sorted((EXAMPLES/"returns").glob("*.brd"))]
    assert set(names) or a.names, "missing samples"
    for name in names:
        table = (EXAMPLES/(name+".tm")).read_text().strip()
        cert = EXAMPLES/"returns"/(name+".brd")
        frame = EXAMPLES/"returns"/(name+".loop")
        events = str(sample_rules(name, table, cert, frame))
        if a.rediscover:
            result = subprocess.run([ROOT/"build/search", table, "--events", events,
                                     "--seconds", "7200"], capture_output=True, check=True)
            assert result.stdout == cert.read_bytes(), name
            print(name, "reproduced from table", flush=True)
        if a.replay:
            check = subprocess.run([ROOT/"build/check", cert, table, "--max-events", events,
                                    "--show-loop"], capture_output=True, check=True, text=True)
            status, details = check.stdout.splitlines()
            assert status.startswith("PASS nonhalting "+table+" ")
            assert details == frame.read_text().strip(), name
            print(status, flush=True)


if __name__ == "__main__":
    main()
