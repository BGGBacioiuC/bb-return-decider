# Independent BRD1 return checker

Use a C++17 compiler supporting `unsigned __int128`, for example Clang or GCC. The standalone checker builds from `verify/` alone. These commands start in the project root.

```sh
make build/check
build/check examples/returns/growth.brd '0RB1LA_1LA1RB' --show-loop
```

Pass a machine table from the **intended problem** as the second argument. Taking it from the certificate defeats the identity check. The program accepts a certificate file and a table, with optional `--max-events N` and `--show-loop`. The default budget is 50,000,000 events. The public #403 replay requires a higher limit.

```sh
build/check examples/returns/403.brd '1RB1RE_1RC0LD_1LB---_1RA1LD_1RA0RF_1RE0LC' --max-events 300000000
```

Exit status 0 and `PASS nonhalting` mean the checker reconstructed a sufficient condition for infinite execution from blank state A, using the given table. This is a standalone software check. Its C++ implementation and compiler are trusted. A rejection is inconclusive, including exhaustion of a resource budget.

## Certificate

Fields use ASCII whitespace. Integers are unsigned decimal. A word consists of bits in oriented left-to-right order, with `-` denoting the empty word. Use one to six rows in state order starting at A. Each row has six characters. Separate rows with underscores. Each row gives the transition on 0, then on 1. Each transition is a write bit, L or R, and a state, or a stop instruction. The supported stop spellings are `---`, `HHH` and any instruction with destination Z. The supplied table must match the certificate byte for byte, including the stop spelling.

```text
BRD1 TABLE SIDE BOOT UNIT TAIL CAP K
PREFIX LOOP WIDTH GAIN SHIFT PRETIME POSTTIME
N
... N rules ...
```

`R` uses the listed coordinates. `L` reverses every move. From blank A the checker executes BOOT individual steps. The first cell to the right of the oriented head is the cut. The checker compares the **entire** right tape there with `CAP UNIT^K TAIL` followed by infinitely many zeros. It reconstructs the left tape directly.

Every event begins with the head just left of the cut. The checker executes the left tape until the head first crosses the cut to the right. At the crossing, STATE is the arrival state. The checker dispatches on STATE, CAP and K. The four forms below cover transitions and changes of the cut.

```text
R STATE CAP GUARD J NEXT NEWCAP OUT
X STATE CAP GUARD NEXT NEWCAP OUT
P STATE CAP GUARD
S STATE CAP GUARD
```

* R and P require K ≥ GUARD. X and S require K = GUARD. Overlapping domains are rejected, even for unused rules. Unreached inputs may be missing.
* R and X run from the first cell of the right word until the first return to the left, ending in NEXT with right word `NEWCAP UNIT^(K-GUARD+OUT) TAIL` padded by zeros. The cut stays fixed.
* P and S reclassify one cell as left tape. The cut increases by one, and the head and state at the crossing are unchanged. The cell comes from the cap if available, otherwise from a unit, reducing K by one and retaining the rest of that unit as the new cap. With an empty cap and K = 0, only S with empty tail can peel a blank. The peel takes no machine steps. The left excursion always takes at least one.

### Why the right rules scale

The checker simulates every X and R on K = GUARD and compares every output bit, the infinite zero tail and the exit state. R additionally certifies a splice. Let u be the length of UNIT and let boundary i be just before right cell i, numbered from zero. The strip from J through J+u−1 must lie entirely inside the unit copies on both input and output.

At boundaries J and J+u the checker compares the complete sequences of states immediately **after** crossing. It counts the initial arrival at boundary 0 and the final departure. The directions at a given boundary alternate, beginning rightward. Matching lists therefore let the run on the left of J+u be joined to the run on the right of J, in crossing order. Every successive excursion has its required state and receives the same cells it saw before. This duplicates one strip in both input and output. Because each strip is one full period long, even a strip beginning mid-unit adds exactly one unit. The crossing lists are preserved at the new joins, so the splice can be repeated. Empty lists describe an untouched strip.

The time added by one splice is exactly the number of source steps reading in the strip. The checker derives the base time and this slope itself. Neither is trusted certificate data.

### Why the loop repeats

After PREFIX events the checker saves the state, cap, counter, cut and WIDTH cells immediately to the left of the cut. After LOOP positive-duration events, it checks that the state, cap and suffix are identical at the new cut, the cut advanced by SHIFT and the counter increased by GAIN. Both changes are nonnegative. It compares both absolute step counts with PRETIME and POSTTIME. It also checks that no loop read fell below the **original** cut minus WIDTH.

The loop can now be replayed translated by SHIFT. The left excursions read only the matched suffix or cells produced inside the loop. Each right rule sees its original counter plus GAIN. For positive GAIN, the checker forbids X and S throughout the loop, so every rule remains applicable and preserves that extra amount. With zero GAIN, exact rules remain applicable too. Induction gives infinitely many events, each with a positive number of raw steps.

## Optional loop frame

After a successful check, `--show-loop` prints a second line. The wrapper saves it as a `.loop` file.

```text
BRL1 TABLE SIDE PREFIX LOOP Q CAP RESERVE STACK
```

Q and CAP describe the start of the loop. STACK gives the WIDTH cells in **nearest-first** order, starting with the scanned cell. The remaining left tape can be arbitrary.

When GAIN is positive, let d be the smallest value of K − GUARD observed at any dispatch in the loop. Subtracting d from the counter at **every** event leaves every guard satisfied and every state and write unchanged. RESERVE is the starting count minus d. Any initial count at least RESERVE supports that same sequence of events. Another proof might use fewer blocks. For zero GAIN, RESERVE gives the actual count and the conditional export requires equality.

The frame is a hint for [Rocq](rocq.md). Verifying the local return checks the implication from reaching that frame to non-halting. A proof that the blank machine reaches it is a separate obligation.

## Implementation and limits

* `machine.hpp` parses the supplied table, handles reflection and accounts for time.
* `left.hpp` stores the left half in 13-bit tiles, with a possibly shorter last tile. It computes a memo entry only for an encountered combination of length, bits, state and direction. Each entry simulates to the first departure and records the output, direction, state, time and **exact** lowest read offset. No signature uses probabilistic hashes.
* `wall.hpp` checks the rules and constructs a disjoint dispatch table. `check.cpp` handles parsing, initialization and the two replay intervals.

The checker bounds file size at 1 MiB and token length at 256 bytes. It supports 1–6 states, up to 10,000,000 boot steps, 1–32 unit bits, up to 63 cap or tail bits, up to 4,096 rules, GUARD and OUT up to 64 and WIDTH between 1 and 1,048,576. Step counts use checked unsigned 128-bit arithmetic. Other certificate numbers and the event budget are bounded by 10¹².

Each base right walk gets up to 2,000,000 steps with 20,000,000 total. Each new left tile entry gets up to 65,535 steps with 200,000,000 total. A left walk must make fewer than 2²³ full-tile visits. The aggregate full-tile budget is 128 times the event budget plus 2²⁰. Left storage can grow to 2²⁷ tiles. These limits can reject valid witnesses.

## Regression checks

```sh
make test-cpp
```

The Python cases exercise malformed input, bad witnesses, translated returns, growing counters, unaligned strips and exact read depths. The differential test compares 5-bit and 13-bit services against individual raw transitions on public #231, #254 and #403. Each comparison checks written cells, exit state, duration and leftmost read. These finite tests exercise the implementation and make no separate classification claim.
