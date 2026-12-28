# BB Return Decider

**Find repeatable tape configurations that prove a binary Turing machine runs forever.** Give the tool a transition table or a list of holdouts. It searches from a blank tape in state A, writes a compact witness for each return it finds and runs a separate checker against the original table.

This is a **partial decider**. It works best when the head repeatedly crosses a region of identical blocks and does complicated work at one edge. The key question is whether the machine can repeat that work forever, even as the tape grows. A failed search returns `UNKNOWN`.

[Quick start](#quick-start) · [Try your table](#try-your-own-machine) · [Screen a list](#screen-a-list-of-holdouts) · [Examples](#known-bb6-examples) · [Proof export](docs/rocq.md) · [Certificate format](docs/certificate.md) · [Related work](docs/prior-work.md)

## Quick start

Use a 64-bit Unix-like system, Make, Python 3.9+ and a C++17 compiler with `unsigned __int128`, such as Clang or GCC. The search and checker run on the CPU. Python uses only the standard library. The optional proof tools were tested with Coq 8.20.1.

```sh
git clone https://github.com/BGGBacioiuC/bb-return-decider.git
cd bb-return-decider
make -j2
./bb-return '0RB1LA_1LA1RB' --out demo
cat demo/summary.tsv
```

Expect `REPLAYED_NONHALT`. The first eight events build a reserve of eight ones. After one more event the scanned bit and control state are back, the reserve has grown by one, and the head never needed to inspect anything farther to the left. The same argument applies again.

An **event** combines an excursion on the irregular side of the tape with a response on the repeated side. Its duration in raw machine steps can grow from one event to the next.

To audit the result, run just the verifier. Supply the intended machine from your original input. The checker has its own parser, tape engine and rule checker, and can be built from [verify/](verify) alone.

```sh
build/check demo/000001.cert '0RB1LA_1LA1RB' --show-loop
```

The first line should start with `PASS nonhalting`. The second line records the tape segment and reserve that suffice to repeat the loop. The demo needs only five ones for the particular rule it found. The blank run has eight when the loop starts.

## Try your own machine

Copy the machine's transition table from your source. Change just the value of `table` below. For a first run, leave the sample value in place. It is a synthetic machine with six rows, two of which are unused.

```sh
table='0RB1LD_0RC---_1LD1RB_0LA---_------_------'
./bb-return "$table" --events 2000000 --seconds 60 --verbose --out trial
cat trial/summary.tsv
```

On this example the program discovers the two-cell block `01`. It finds a return from raw step 144 to 180 that adds one block. The early failed trials in the log only rule out those particular guesses within budget.

If the row says `REPLAYED_NONHALT`, send the original table and certificate to a reviewer. They can check this run with

```sh
build/check trial/000001.cert "$table" --max-events 2000000 --show-loop
```

For `UNKNOWN`, read `trial/000001.log` and use the suggestions below. Choose a fresh `--out` directory for another attempt. If the table starts with a dash, place it last after `--`, as in `./bb-return --out trial2 -- "$table"`.

## Screen a list of holdouts

Prepare one table per line. Each row describes a state, starting with A. Read the instruction for 0 first and the instruction for 1 second. Separate states with underscores. Write a stop as `---`, `HHH` or a transition to Z. The program accepts one to six states. Blank lines and comments starting with `#` are ignored.

```sh
cat examples/growth.tm examples/403.tm > machines.txt
./bb-return --input machines.txt --events 1000000 --seconds 30 --out first-pass
cat first-pass/summary.tsv
```

This first pass should find the small example and leave #403 undecided. To try the second physical line with a larger search budget, run

```sh
./bb-return --input machines.txt --row 2 --events 300000000 --seconds 600 \
  --progress 25000000 --out longer-run
```

The wrapper processes one machine at a time and flushes each result to `summary.tsv`. Output directories must be new. Omit `--out` to use a timestamped directory under `runs/`. Every run stays local. Nothing is submitted automatically.

| Result | What to do next |
|---|---|
| `REPLAYED_NONHALT` | Save the original table, `.cert`, `.loop` and log. The independent C++ checker replayed a sufficient condition for non-halting. For a formal result, [check the theorem in Rocq](docs/rocq.md). |
| `UNKNOWN` | Inspect the log. A budget ran out or this representation failed to close a loop. The machine is still undecided by this run. |
| `HALTED` | The raw interpreter reached a terminal instruction. The reported count excludes that instruction. Add one for the conventional Busy Beaver step count. |
| `UNVERIFIED` | Search found a candidate but independent replay failed or timed out. Keep the table in the undecided set. |
| `ERROR` | Check the input and log for invalid options, malformed tables or execution errors. |

Read the **result column** for each machine. The wrapper exits successfully for a completed batch even if some rows are `UNKNOWN`. A row with `ERROR` or `UNVERIFIED` makes the batch exit with status 2.

### Where to spend more time

* **No useful repeated region.** Run with `--verbose` to inspect the numbered trial runs. Try `--sample 1000000 --unit-limit 32 --patterns 12` to look later and consider more block lengths. Use `--pick N` with the same discovery options to force a promising orientation and block.
* **Stable rules and a growing reserve.** Raise `--events` and `--seconds` together. A large raw step count, a growing counter or a repeated picture alone gives no classification.
* **The irregular side reaches far back.** Try `--width 32768`. The checker must see every cell read below the starting boundary during the loop. A repeated short prefix can be misleading.
* **Planning a batch.** The default main search has 1,000,000 events and a soft 60-second limit per table. Set `--check-seconds` separately to bound replay. `--memory` caps the packed search tape in MiB, excluding caches and the separate verifier. See `./bb-return --help`.

Before announcing a result, confirm the exact transition table against the current list and search for existing proofs. List positions change. A successful software replay is useful evidence for a candidate exclusion. A project may require a kernel-checked blank-tape proof in its own model before updating its list.

## Try two archived machines

These make quick six-state tests. They were **already proved non-halting** and come from the [November 2025 list of 1,534 machines](https://wiki.bbchallenge.org/w/images/0/02/BB6_holdouts_1534.txt). Use that list's row numbers here. The Christmas list uses different numbering.

```sh
cat examples/archive-554.tm examples/archive-861.tm > archive.txt
./bb-return --input archive.txt --out archive-demo
cat archive-demo/summary.tsv
```

Both rows should say `REPLAYED_NONHALT` at default settings. These are one transition graph with two starting states. Relabeling ABCDEF as EFABCD carries the first graph to the second, so starting the second in A corresponds to starting the first in C. Both increase the reserve by 3,587 blocks and move the boundary 14,553 cells. The program chose different placements of the repeated word and counts different numbers of events.

| Old row | Events before return begins | Events in loop | Bits required | Earlier BusyCoq proof |
|---|---:|---:|---:|---|
| [#554](examples/archive-554.tm) | 131,072 | 75,253 | 1,218 | [nonhalt152](https://github.com/ccz181078/busycoq/blob/d5319045253fda8ea513da0f3d668e98a7c6af0d/verify/FARv1.v#L458-L459) |
| [#861](examples/archive-861.tm) | 131,072 | 77,960 | 985 | [nonhalt153](https://github.com/ccz181078/busycoq/blob/d5319045253fda8ea513da0f3d668e98a7c6af0d/verify/FARv1.v#L461-L462) |

BusyCoq's proof statements reflect the tape, swapping L and R in the original strings. To regenerate both witnesses from the tables, compare them byte for byte with the [saved examples](examples/returns) and replay them independently, run

```sh
python3 tests/examples.py --rediscover --replay archive-554 archive-861
```

## Known BB(6) examples

The method grew out of the proofs for #403, #231 and #254. The fourth row shows how the idea can extend to a stream of mixed words. The numbers refer to the [25 December list of 465 representatives](https://wiki.bbchallenge.org/w/images/a/a3/BB6_holdouts_465.txt), counted from one. The example inputs contain only the transition tables. For the first three rows the general search reads no machine-specific rules, saved checkpoints or known periods.

| Row | Machine ID | Result and method | BusyCoq status |
|---|---:|---|---|
| [#403](examples/403.tm) | 151599 | [Repeatable suffix](https://github.com/BGGBacioiuC/bb6-151599-returns/tree/main/151599) | [Merged PR #166](https://github.com/ccz181078/busycoq/pull/166) |
| [#231](examples/231.tm) | 81504 | [Shared 50-visit return](https://github.com/BGGBacioiuC/bb6-81504-92364) | [Merged PR #167](https://github.com/ccz181078/busycoq/pull/167) |
| [#254](examples/254.tm) | 92364 | [Reflected companion](https://github.com/BGGBacioiuC/bb6-81504-92364) | [Merged PR #167](https://github.com/ccz181078/busycoq/pull/167) |
| [#299](examples/299.tm) | 106785 | [Shifted stream and 288-cell return](https://github.com/BGGBacioiuC/bb6-106785) | [PR #169](https://github.com/ccz181078/busycoq/pull/169) · [Rocq theorem](https://github.com/BGGBacioiuC/bb6-106785/blob/main/certificate/BB6Stream.v) |

On #403 the general search finds a return after 134,217,728 prefix events and 114,793,121 loop events. The loop needs 1,193 bits of the irregular side and adds 4,066,556 copies of `10100011`. The specialized proof counts arithmetic rounds differently.

```sh
build/check examples/returns/403.brd "$(cat examples/403.tm)" --max-events 300000000
```

The included [certificate](examples/returns/403.brd) is a compact recipe for replay. The verifier still executes all 249,010,849 events. Its default cap is 50 million, so the larger limit above is intentional.

On **#231 and #254**, the two searches independently pick opposite sides of the tape. Each finds a sufficient 124-bit pattern at event 6,124,339,200. The pattern returns 108 events later, the cut moves 25 cells and the reserve gains 25 ones. The earlier proofs count 50 visits using different boundaries. Neither count is a claim of minimal period.

To reproduce the long runs on either table, choose its row number. On the development Mac, a search took about 17 minutes and independent replay about 29 minutes per machine. Both raw step counts exceed 64 bits.

```sh
n=231  # or 254
python3 tests/examples.py --rediscover --replay "$n"
```

For a faster check, [compile the two short return proofs](docs/rocq.md#two-long-prefixes-with-short-returns). The kernel checks the repeating part of each run, conditional on reaching its starting frame. See the linked blank-tape proofs for reachability.

### #299 uses a shifted stream

[Machine 106785](examples/299.tm) is **non-halting from blank**. The [Rocq proof](https://github.com/BGGBacioiuC/bb6-106785/blob/main/certificate/BB6Stream.v) and [BusyCoq PR #169](https://github.com/ccz181078/busycoq/pull/169) show how to adapt the return argument when the far side contains a mixture of words.

The general search expects copies of one block. Here, a trip across the right stream puts `10` in front of the same stream. A [specialized checker](https://github.com/BGGBacioiuC/bb6-106785/tree/main/certificate) verifies that rule and follows the cells near the head. [ShiftLoop for #177](https://github.com/ccz181078/busycoq/pull/168) inspired this approach.

At a cut 416 raw steps from blank, start counting stream trips. After 43,056,149 trips a particular 288-cell left edge suffices. Another 607,067,261 trips restore that edge, state C and the stream property. Each segment works for any older tape satisfying its entry conditions, so the same proof applies again.

This example has no `BRD1` certificate. From the decider root, compare the table and try the short controls, then run the full proof if you have Coq 8.20.1 and the native compiler.

```sh
git clone https://github.com/BGGBacioiuC/bb6-106785.git
cmp examples/299.tm bb6-106785/machine.tm
(cd bb6-106785 && bash verify.sh engine)
(cd bb6-106785 && JOBS=2 bash verify.sh full)
```

With C++17 and Python 3.9+, `(cd bb6-106785 && bash verify.sh replay288)` runs the separate computational check. The [independent Linux replay](https://github.com/BGGBacioiuC/bb6-106785/blob/main/verification/README.md#independent-replay) covers the earlier 646-cell experiment. This example needs a machine-specific stream rule. The general CLI does not infer that rule from `examples/299.tm`.

## Why forgetting old tape is safe

Imagine moving a boundary along the tape. On one side is irregular data. The other side has a short prefix, repeated copies of one word, a fixed ending and blanks. The copy count is the reserve.

1. Find a run that returns to the same control state and short prefix. Record how far into the old irregular data the head actually reads.
2. Require **every bit it depended on** to recur at the new boundary. The checker compares the bits directly and verifies that the boundary only moved away from the forgotten data.
3. Require the reserve to hold steady or increase. If it increases, every rule in the loop must work with extra copies. Matching crossing histories at two cuts justify inserting another copy of a repeated word.
4. Repeat the same reasoning from the new boundary. Every iteration makes positive progress, so a first halt is impossible.

The [certificate specification](docs/certificate.md) gives the checks and limits. [Related work](docs/prior-work.md) covers crossing sequences, bouncer deciders, other accelerators and the scope of our comparisons.

## Verification

```sh
make test
make test-proof     # optional, requires Coq 8.20.1
```

`make test` includes raw-step comparisons, malformed and altered certificates, mirrored machines, and the BB(1) through BB(5) champions as halting controls. Long replays are opt-in. Use `python3 tests/examples.py --replay 403` to reproduce the longer check and `--rediscover` to regenerate a certificate from the table.

The [Rocq guide](docs/rocq.md) explains full proofs for small runs, conditional loop proofs for long prefixes, individual rewrite proofs, and the optional BusyCoq bridge. All four examples have separate formal proofs. The [#299 certificate](https://github.com/BGGBacioiuC/bb6-106785/tree/main/certificate) uses a specialized block interpreter. This exporter cannot replay billions of events in the kernel.

Developed by BGGBacioiuC with AI assistance. This is an independent research tool.
