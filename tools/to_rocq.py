#!/usr/bin/env python3
"""Turn a BRD1 proposal into a standalone Rocq proof script.

The script is untrusted. Only a successful kernel check of its actual statement
establishes anything. The full mode replays small examples on a finite zipper.
Large examples can use --rules-only to certify the parametric right excursions.
For a short loop after a long prefix, --loop-from proves the implication from
reaching an explicit frame to non-halting. Reachability remains a premise.
"""
import argparse
from pathlib import Path
import re
import sys

BITS = re.compile(r"[01]+")
STEP = re.compile(r"---|HHH|[01][LR][A-FZ]")
MAX_INPUT = 1048576


def require(ok, message):
    if not ok:
        raise ValueError(message)


def bitword(s, maxlen=63):
    if s == "-":
        return ""
    require(len(s) <= maxlen and BITS.fullmatch(s), "invalid bit string")
    return s


def number(s, maximum=10**12):
    require(len(s) <= 39 and re.fullmatch(r"[0-9]+", s) and int(s) <= maximum,
            "invalid number")
    return int(s)


def seq(items):
    return "[" + "; ".join(items) + "]"


def bits(s):
    return seq("true" if b == "1" else "false" for b in s)


def table_ops(code, side):
    rows = code.split("_")
    require(1 <= len(rows) <= 6, "expected 1 to 6 states")
    tm = {}
    for q, row in enumerate(rows):
        require(len(row) == 6, "wrong row length")
        for b in (0, 1):
            t = row[3*b:3*b+3]
            require(STEP.fullmatch(t), "invalid transition")
            if t in ("---", "HHH") or t[2] == "Z":
                continue
            dst = ord(t[2])-65
            require(0 <= dst < len(rows), "unknown destination state")
            tm[q, b] = (int(t[0]), 1 if t[1] == side else -1, dst)
    return tm, len(rows)


def history(tm, state, inp, next_state, out, budget):
    """Make the two histories of each cell explicit via adjacent gap lists."""
    extent = max(len(inp), len(out))
    data = [int(x) for x in inp.ljust(extent, "0")]
    cuts = [[] for _ in range(extent + 1)]
    cuts[0].append(state)
    pos = 0
    steps = 0
    while pos >= 0:
        require(steps < budget, "base excursion exceeds the export budget")
        steps += 1
        if pos == len(data):
            data.append(0)
            cuts.append([])
        action = tm.get((state, data[pos]))
        require(action is not None, "halt in right excursion")
        data[pos], direction, state = action
        cuts[pos + (direction == 1)].append(state)
        pos += direction
    require(state == next_state, "wrong right exit state")
    require("".join(map(str, data)).rstrip("0") == out.rstrip("0"), "wrong output word")
    histories = []
    for gap in cuts[:-1]:
        require(len(gap) % 2 == 0, "odd crossing count")
        histories.append(seq(f"({a},{b})" for a, b in zip(gap[::2], gap[1::2])))
    return len(data)-len(inp), len(data)-len(out), seq(histories), steps


def generate(path, expected, only, fuel, zeros, busycoq=False, frame=None):
    with path.open("rb") as stream:
        raw = stream.read(MAX_INPUT+1)
    require(len(raw) <= MAX_INPUT, "more than 1 MiB")
    tokens = iter(raw.decode("ascii").split())
    take = lambda: next(tokens)
    require(take() == "BRD1", "unknown version")
    code = take()
    require(code == expected, "machine does not match expected table")
    side = take()
    require(side in ("R", "L"), "invalid side")
    tm, states = table_ops(code, side)

    def state(s):
        require(len(s) == 1 and 0 <= ord(s)-65 < states, "invalid state")
        return ord(s)-65

    boot = number(take(), 10**7)
    unit = bitword(take(), 32)
    require(unit, "missing unit")
    tail, seed, initial = bitword(take()), bitword(take()), number(take())
    pre, loop, width, gain, shift = [number(take()) for _ in range(5)]
    before, after = number(take(), 2**128-1), number(take(), 2**128-1)
    require(loop and width and before < after and shift <= loop, "invalid return header")
    if frame is not None:
        require(not only and not busycoq, "choose one proof mode")
        with frame.open("rb") as f:
            entry = f.read(MAX_INPUT+1)
        require(len(entry) <= MAX_INPUT, "oversize frame")
        fields = entry.decode("ascii").split()
        require(len(fields) == 9 and fields[:5] == ["BRL1", code, side, str(pre), str(loop)],
                "unexpected table or interval in loop frame")
        start, front = state(fields[5]), bitword(fields[6])
        reserve = number(fields[7], 100000)
        stack = bitword(fields[8], 100000)
        require(len(stack) == width and loop <= 100000, "unsupported loop size")
        comments = "Conditional return only. Requires a separate proof of reachability."
    elif only:
        comments = "Parametric rules only. No claim about the full run."
    else:
        require(max(boot, pre+loop, width, initial, fuel, zeros) <= 100000,
                "large replay: use --rules-only or --loop-from for partial proofs")
        comments = "Full replay on the binary tape model of Tape.v."
    lines = [
        f"(* {comments} *)",
        "From Coq Require Import Strings.String List Bool Arith.",
        "Require Import Code.",
        "Import ListNotations.",
        f'Definition original := parse "{code}"%string.',
        f"Definition oriented := {'flip ' if side == 'L' else ''}original.",
        f"Definition block : Side := {bits(unit)}.",
        f"Definition ending : Side := {bits(tail)}.",
    ]
    bulk, rows = [], []
    budget = 1000000
    for i in range(number(take(), 4096)):
        tag, q, cap, guard = take(), state(take()), bitword(take()), number(take(), 64)
        require(tag in ("R", "X", "P", "S"), "unknown rule")
        action = "Peel"
        if tag in ("R", "X"):
            j = number(take(), 4096) if tag == "R" else 0
            dst, new, out = state(take()), bitword(take()), number(take(), 64)
            if only and tag == "X":
                continue
            a, b, hs, cost = history(tm, q, cap + unit*guard + tail,
                                      dst, new + unit*out + tail, budget)
            budget -= cost
            if tag == "R":
                lines.extend([
                    f"Definition r{i} := rule {q} {bits(cap)} {guard} {j} {dst} {bits(new)} {out}.",
                    f"Definition c{i} := from_histories block ending r{i} {a} {b} {hs}.",
                ])
                bulk.append(f"(r{i},c{i})")
                action = f"(Bulk r{i} c{i})"
            else:
                action = f"(Once {bits(new)} {out} {a})"
        ranged = "true" if tag in ("R", "P") else "false"
        rows.append(f"suggest {q} {bits(cap)} {guard} {ranged} {action}")
    require(next(tokens, None) is None, "extra data")
    if only:
        require(bulk, "no parametric right rules to export")
        lines.extend([
            "Definition entries : list entry := " + seq(bulk) + ".",
            "Theorem all_bulk_rules : sound_rules oriented block ending entries.",
            "Proof. apply sound_rules_ok. vm_compute. reflexivity. Qed.",
            "Print Assumptions all_bulk_rules.",
        ])
    else:
        lines.append("Definition hints : list HintRow :=\n  [" + ";\n   ".join(rows) + "].")
    if frame is not None:
        growth = "true" if gain else "false"
        lines.extend([
            f"Definition start_frame := frame {start} {bits(stack)} {bits(front)} {reserve}.",
            "Definition reaches_frame : Prop :=",
            f"  exists t i, valid_extra {growth} i /\\",
            "    reach oriented blank (before_event block ending start_frame t i).",
            f'Theorem nonhalt_if_reached : reaches_frame -> ~ halts (parse "{code}"%string).',
            "Proof.",
            "  intro H.",
            "  apply reflect_nonhalt." if side == "L" else "  change (~ halts oriented).",
            "  apply (@loop_after oriented block ending (choose hints)",
            f"         {fuel} {growth} {width} {loop-1} start_frame).",
            "  - vm_compute. reflexivity.",
            "  - exact H.",
            "Qed.",
            "Print Assumptions nonhalt_if_reached.",
        ])
    elif not only:
        lines.extend([
            f'Theorem nonhalt : ~ halts (parse "{code}"%string).',
            "Proof.",
            "  apply reflect_nonhalt." if side == "L" else "  change (~ halts oriented).",
            "  apply (@verify_sound oriented block ending (choose hints)",
            f"           {fuel} {boot} {zeros} {bits(seed)} {initial} {pre} {loop} {width} "
            f"{'true' if gain else 'false'}).",
            "  vm_compute. reflexivity.",
            "Qed.",
            "Print Assumptions nonhalt.",
        ])
    if busycoq:
        require(not only and len(code.split("_")) == 6,
                "--busycoq requires a full six-state export")
        target = f'(Individual62.TM_from_str "{code}"%string)'
        lines.extend([
            "From Coq Require Import Lia.",
            "Require Import BusyBridge.",
            "Local Close Scope sym_scope.",
            "Local Open Scope nat_scope.",
            f"Theorem busy_nonhalt : ~ BI.halts {target} BI.c0.",
            "Proof.",
            "  apply (transport6 original).",
            "  - intros [|[|[|[|[|[|n]]]]]] b H; try lia;",
            "      destruct b; vm_compute; intuition lia.",
            "  - exact nonhalt.",
            "Qed.",
            f"Theorem subtree : BE.subtree_known {target}.",
            "Proof. exact (cover6 _ busy_nonhalt). Qed.",
            "Print Assumptions busy_nonhalt.",
            "Print Assumptions subtree.",
        ])
    return "\n".join(lines)+"\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("certificate", type=Path)
    parser.add_argument("table", help="expected transition table")
    parser.add_argument("--rules-only", action="store_true", help="no non-halting statement")
    parser.add_argument("--loop-from", type=Path, help="prove a conditional loop from a .loop frame")
    parser.add_argument("--busycoq", action="store_true", help="also prove the BusyCoq six-state statements")
    parser.add_argument("--fuel", type=int, default=2048, help="steps per explicit excursion")
    parser.add_argument("--zeros", type=int, default=512, help="extra left blanks at the seed")
    parser.add_argument("-o", type=Path, help="new .v file (default stdout)")
    args = parser.parse_args()
    require(0 < args.fuel <= 100000 and 0 <= args.zeros <= 100000, "invalid fuel or padding")
    result = generate(args.certificate, args.table, args.rules_only, args.fuel, args.zeros, args.busycoq, args.loop_from)
    if args.o is None:
        sys.stdout.write(result)
    else:
        with args.o.open("x", encoding="ascii") as f:
            f.write(result)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, StopIteration, RuntimeError) as exc:
        sys.exit(f"ERROR {exc or 'truncated certificate'}")
