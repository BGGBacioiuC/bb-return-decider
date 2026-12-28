# Exporting a proof

The search, C++ verifier and Python exporter are separate programs. An exported `.v` file is a proposal. Inspect the machine string, the initial configuration and the exact theorem, then compile it, check assumptions and run `coqchk`.

Use Coq 8.20.1 with the standard library, `coqc` and `coqchk` on PATH. Work in the project root. Every `-o` path below must be new.

```sh
make proof
```

This compiles the generic development into `build/rocq/` and runs `coqchk`. The included sources use no proof admissions or extra axioms. The generated examples print `Closed under the global context`.

| Export | Conclusion | What remains |
|---|---|---|
| Default | `nonhalt` proves non-halting from blank state A in [Tape.v](../proof/Tape.v). | Check the machine string and whether the target project requires a bridge. |
| `--loop-from FILE` | `nonhalt_if_reached` proves that reaching a particular family of configurations suffices for non-halting. | Prove `reaches_frame` from blank. |
| `--rules-only` | `all_bulk_rules` proves every exported R rule for all allowed counts. | Prove the seed, reachable sequence, left excursions and an infinite return. |
| `--busycoq` | Full mode plus the six-state BusyCoq non-halting and subtree statements. | Verify the upstream target and its place on the list. |

A machine with a large prefix may have a short loop. A long loop may still use only a few bulk rules. Pick the strongest mode that fits. The exporter is deliberately conservative. It rejects full replays above 100,000 events and applies similar size limits to the initial run and frame. Even smaller proofs can be too expensive. `--fuel` bounds a single explicit excursion and `--zeros` adds finite left blank padding. Increasing them can help if evaluation fails.

## Full example

```sh
table='0RB1LA_1LA1RB'
python3 tools/to_rocq.py examples/returns/growth.brd "$table" -o build/rocq/Growth.v
(cd build/rocq && coqc -q Growth.v && coqchk -silent Growth)
```

Look for `Theorem nonhalt : ~ halts (parse "0RB1LA_1LA1RB"%string).` The [parser](../proof/Code.v) binds the statement to the printed table. A missing transition stops the machine. The proof uses the unreflected table in its conclusion even when search used the reflected orientation.

For your own table, replace the certificate with the `.cert` from the run directory and pass the exact table independently. Generated files depend only on this repository's proof modules unless `--busycoq` is selected.

## Prove just the return

```sh
python3 tools/to_rocq.py examples/returns/growth.brd '0RB1LA_1LA1RB' \
  --loop-from examples/returns/growth.loop -o build/rocq/LocalReturn.v
(cd build/rocq && coqc -q LocalReturn.v && coqchk -silent LocalReturn)
```

The checked theorem has a premise. On the example, reachability requires state A scanning a zero next to at least five ones followed by blanks on the right. The left continuation may be arbitrary. The proof uses the loop to handle every permitted continuation and reserve. The full example above also establishes reachability from blank.

For a new case use the `.loop` saved by the wrapper. To reconstruct that file from a certificate, capture the second line of a **successful** `build/check ... --show-loop` run. A frame by itself cannot establish reachability. [The certificate guide](certificate.md) explains the orientation and the guard calculation.

### Two long prefixes with short returns

The paired examples reach a 108-event loop after more than six billion events. The files below contain only the part of the irregular tape used in the loop. Use a larger explicit excursion budget for these two machines.

```sh
for n in 231 254; do
  python3 tools/to_rocq.py "examples/returns/$n.brd" "$(cat examples/$n.tm)" \
    --loop-from "examples/returns/$n.loop" --fuel 8192 -o "build/rocq/Local$n.v" || exit 1
done
(cd build/rocq && coqc -q Local231.v && coqc -q Local254.v && coqchk -silent Local231 Local254)
```

Both conclusions are conditional. Check `Print Assumptions` and the `reaches_frame` premise separately. A theorem with an explicit premise can be closed under the global context. The C++ replay starts at blank and covers the prefix. The [specialized Rocq proofs](https://github.com/BGGBacioiuC/bb6-81504-92364) prove non-halting from blank independently.

## Prove the repeating rewrites of a large machine

```sh
python3 tools/to_rocq.py examples/returns/403.brd "$(cat examples/403.tm)" \
  --rules-only -o build/rocq/Rules403.v
(cd build/rocq && coqc -q Rules403.v && coqchk -silent Rules403)
```

This checks 107 parametric right excursions, including the step-count formula for each. It leaves out cut changes, singleton rules and the long trajectory. The [existing full proof of 151599](https://github.com/BGGBacioiuC/bb6-151599-returns/tree/main/151599) covers the blank machine separately.

## BusyCoq integration for six states

The optional [bridge](../proof/BusyBridge.v) embeds finite lists padded by zeros into infinite streams. It checks every source transition against BusyCoq's own table parser, transports the blank-tape theorem and applies the upstream result for extending a partial table.

This example uses [BusyCoq revision d531904](https://github.com/ccz181078/busycoq/tree/d5319045253fda8ea513da0f3d668e98a7c6af0d/verify). Set `BUSYCOQ` to an **absolute** path to its `verify` directory. For a fresh checkout, use a separate directory outside this project.

```sh
git clone https://github.com/ccz181078/busycoq.git ../busycoq-for-returns
git -C ../busycoq-for-returns checkout --detach d5319045253fda8ea513da0f3d668e98a7c6af0d
BUSYCOQ="$(cd ../busycoq-for-returns/verify && pwd)"
make -C "$BUSYCOQ" Makefile.coq
make -C "$BUSYCOQ" -f Makefile.coq -j1 Individual62.vo Enumerate62Proof.vo
make test-busy BUSYCOQ="$BUSYCOQ"
```

The test pads the small example and its reflection to six rows with unreachable states. It checks `busy_nonhalt` and `subtree` against BusyCoq and rejects an altered target that halts immediately. For your own short six-state witness, use the same `BUSYCOQ` setting.

```sh
table='0RB1LA_1LA1RB_------_------_------_------'
./bb-return "$table" --out six-demo
python3 tools/to_rocq.py six-demo/000001.cert "$table" --busycoq -o build/rocq/Six.v
(
  cd build/rocq &&
  coqc -q -Q "$BUSYCOQ" BusyCoq -Q "$BUSYCOQ/BigInt" BigInt Six.v &&
  coqchk -silent -Q "$BUSYCOQ" BusyCoq -Q "$BUSYCOQ/BigInt" BigInt Six
)
```

## What the kernel checks

[Pumping.v](../proof/Pumping.v) and [Rules.v](../proof/Rules.v) check crossing histories. [Return.v](../proof/Return.v) interprets a finite policy, simulates left excursions with an explicit read boundary and proves that a repeatable frame gives infinite progress. In full mode the proof evaluates this interpreter starting from the actual blank tape. Hints can fail to compute a proof. They cannot change the statement accepted by the kernel.

The non-halting theorem is qualitative. The C++ replay separately checks the two raw clocks and the precise shift and gain claimed in the witness. Inspect the printed statements before citing any of those quantities in a formal claim.
