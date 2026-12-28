# Related work and scope

The search uses established ideas. No priority claim is intended. A search of public repositories cannot rule out equivalent programs under other names or in unpublished branches.

* F. C. Hennie's [1965 paper, Corollary 1, p. 558](https://www.eecs.tufts.edu/~aloupis/comp260/lectures/hennie-1965.pdf#page=6) explains how matching crossing sequences permit duplication of a tape segment. Our [splice proof](../proof/Pumping.v) and [rule checker](../proof/Rules.v) formalize the local computation used here.
* [Translated cyclers](https://wiki.bbchallenge.org/wiki/Translated_Cyclers) already exploit the fact that a computation can move away from tape that no future iteration needs. [Bouncers](https://wiki.bbchallenge.org/wiki/Bouncer) have a growing repeating part. See [Iijil1's Bouncers](https://github.com/Iijil1/Bouncers), [Tony Guilfoyle's Bouncers](https://github.com/TonyGuil/bbchallenge/tree/main/Bouncers) and [the BB(5) paper](https://www.cs.cmu.edu/~cdm/projects/BusyBeaver/BlanchardEal2025-busy-beaver-5.pdf#page=38).
* [Quick_Sim](https://github.com/sligocki/busy-beaver) includes macro-machine acceleration. The [Busy Beaver Explorer](https://github.com/fractal-geometry-explorer/busy-beaver-explorer) contains particularly close work. Its [slicememo](https://github.com/fractal-geometry-explorer/busy-beaver-explorer/blob/e40ea221858400954a5cfb741551f53dd44e4f31/tools/c/slicememo.cpp) keeps repeat counts separate from local state, with lower bounds and affine time costs. Its [closedjump](https://github.com/fractal-geometry-explorer/busy-beaver-explorer/tree/e40ea221858400954a5cfb741551f53dd44e4f31/tools/py/closedjump) provides a finder and independent checker for a different family of non-halting returns.
* When the far side is an irregular stream that gets shifted intact, see [SerbianKnifeFight’s ShiftLoop decider in BusyCoq PR #168](https://github.com/ccz181078/busycoq/pull/168). It remembers a verified round trip into a particular suffix and uses that information in later trips. This tool’s BRD1 format requires a periodic side with a short cap and tail.
* The [BusyCoq](https://github.com/ccz181078/busycoq) project supplies the six-state machine semantics and enumeration goal used in the optional bridge. The standalone proof scripts and the C++ checker run without that dependency.

## What this implementation packages

The input is a raw binary transition table. The program tries both orientations, guesses a periodic side, derives right-side rewrites, and tracks the exact depth of reads on the irregular side. A success comes with a short list of rules and a replay interval. A separately implemented checker starts from the original table on blank tape. The Rocq exporter can isolate a short return even if reaching it was expensive. See [the certificate argument](certificate.md) and [proof modes](rocq.md).

The design grew out of the [151599 proof](https://github.com/BGGBacioiuC/bb6-151599-returns/tree/main/151599) and the [81504 and 92364 proofs](https://github.com/BGGBacioiuC/bb6-81504-92364). The specialized proofs remain the references for those results. They predate this general tool. The examples are known successes selected to test the method, so they cannot estimate its success rate on unseen machines.

## A bounded comparison

I ran [Tony Guilfoyle's implementation at this revision](https://github.com/TonyGuil/bbchallenge/tree/23d6490da5b17c0c0632c56b528a981c4da55cf3/Bouncers) with the documented time and space settings, one table at a time. This used Apple Clang in C++20 mode with `off64_t` mapped to `off_t` and `fseeko64` to `fseeko` on macOS. To reproduce with a built executable, set `BOUNCERS` to its path and run the following from the root of this repository.

```sh
"$BOUNCERS" -N2 -H1 -T1000000 -S20000 "-M$(cat examples/growth.tm)"
for name in 403 231 254; do
    "$BOUNCERS" -N6 -H1 -T1000000 -S20000 "-M$(cat examples/$name.tm)"
done
```

At these settings it decided the two-state growth example and left the three six-state examples undecided. The limits here count raw steps and tape space. Our much longer runs count excursions and can cover far more raw steps. This experiment makes no claim about equal performance budgets, other parameters, other deciders, or novelty.
