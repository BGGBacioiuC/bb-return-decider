"""Small positive and negative regression cases for the BRD1 checker."""
import pathlib
import subprocess
import sys
import tempfile

checker = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "./check").resolve()
directory = tempfile.TemporaryDirectory(dir=pathlib.Path.cwd())
filename = pathlib.Path(directory.name) / "toy.cert"
cases = 0


def run(body, *, table=None, extra=(), error=None):
    global cases
    filename.write_text(body, encoding="ascii")
    cmd = [str(checker), str(filename)]
    if table is None:
        table = body.split()[1]
    if table:
        cmd.append(table)
    result = subprocess.run(cmd + list(extra), text=True, capture_output=True, timeout=5)
    if error is None:
        ok = (result.returncode == 0 and not result.stderr
              and result.stdout.startswith("PASS nonhalting " + table + " "))
    else:
        ok = (result.returncode == 1 and not result.stdout
              and result.stderr.startswith("REJECT " + error))
    if not ok:
        raise AssertionError((body[:500], error, result))
    cases += 1


blank = """BRD1 0RA0RA_------ R 0 1 - - 0
0 1 1 0 1 0 1
1
S A - 0
"""
run(blank)
run(blank.replace("0RA", "0LA").replace(" R ", " L "))
run(blank.replace("0 1 1 0 1 0 1", "30000 1 1 0 1 30000 30001"))
run(blank.replace("0 1 1 0 1 0 1", "30000 1 1 0 1 30000 30001"),
    extra=("--max-events", "30000"), error="event budget")
run(blank, table="", error="usage")
run(blank, table="0LA0LA_------", error="machine does not match")
run(blank, extra=("--max-events", "-1"), error="expected an unsigned decimal")
run(blank + "garbage", error="extra certificate data")
run(blank + "\x00", error="extra certificate data")
run(blank + 1048576 * " ", error="unreadable certificate")
run(blank.replace("BRD1", "BRD2"), error="unknown certificate")
run(blank.replace("0RA", "0RC"), error="invalid target")
run(blank.replace(" R ", " Q "), error="unknown orientation")
run(blank.replace(" R 0 ", " R -1 "), error="expected an unsigned decimal")
run(blank.replace("1 - -", "- - -"), error="empty unit")
run(blank.replace("1 - -", "A - -"), error="invalid or oversized binary")
run(blank.replace("1 - -", "1 - 1"), error="initial right side")
run(blank.replace("1 - -", "1 0 -"), error="zero peel")
run(blank.replace("S A", "P A"), error="zero peel")
run(blank.replace("S A", "S B"), error="missing right rule")
run(blank.replace("S A", "S C"), error="invalid state")
run(blank.replace("S A", "T A"), error="invalid rule tag")
run(blank.replace("S A - 0", "S A -"), error="truncated certificate")
run(blank.replace("1 0 1\n1", "0 0 1\n1"), error="incorrect cut shift")
run(blank.replace("1 0 1\n1", "1 0 2\n1"), error="wrong final loop time")
run(blank.replace("1 0 1\n1", f"1 0 {2**128}\n1"), error="decimal out of range")
run(blank.replace("1 0 1\n1", f"1 0 {2**128-1}\n1"), error="wrong final")
run(blank.replace("1 0 1\n1", "1 0 1\n2") + "S A - 0\n", error="overlapping")
run(blank.replace("0RA0RA", "------"), error="no verified first departure")
run(blank.replace("0RA0RA", "------").replace("R 0", "R 1").replace("1 0 1\n1", "1 1 2\n1"),
    error="halt during boot")

# State A checks the leftmost zero. B moves right over all ones and adds
# a one before A returns to the leftmost zero. At j=0 the synthetic entry
# and final exit are both needed for matching the crossing sequences.
growth = """BRD1 0RB1LA_1LA1RB R 0 1 - - 0
1 1 1 1 0 2 6
2
X B - 0 A - 1
R B - 1 0 A - 2
"""
run(growth)
run(growth.replace("1 1 1 1 0 2 6", "1 5 1 5 0 2 42"))
run(growth.replace("1 1 1 1 0 2 6", "100 1 1 1 0 10100 10302"))
run(growth.replace("R 0 1 - - 0", "R 2 1 - - 1").replace("1 1 1 1 0 2 6", "0 1 1 1 0 2 6"))
run(growth.replace("1 1 1 1 0 2 6", "1 1 1 0 0 2 6"), error="incorrect counter gain")
run(growth.replace("R B - 1 0", "X B - 1"), error="exact rule used")
run(growth.replace("R B - 1 0", "R B - 1 1"), error="strip outside input")
run(growth.replace("A - 2", "A 1 1"),
    error="strip outside output")
run(growth.replace("A - 2", "A - 3"), error="right output extends")
run(growth.replace("A - 2", "B - 2"), error="wrong right exit state")
run(growth.replace("X B - 0 A - 1", "S B - 1"), error="overlapping")
run(growth.replace("X B - 0 A - 1", "P B - 2"), error="overlapping")
run(growth.replace("R B - 1 0 A - 2", "P B - 1"), error="wrong final")
# First and second crossings now have different state labels.
run(growth.replace("_1LA1RB", "_1LA1RC_1LA1RC"), error="unequal crossing")

# The machine appends 01 at every event. The pump strip
# begins halfway through the first unit and ends halfway through the next.
run("""BRD1 0RB1LD_0RC---_1LD1RB_0LA--- R 0 01 - - 0
2 1 1 1 0 12 24
3
X B - 0 A - 1
X B - 1 A - 2
R B - 2 1 A - 3
""")

# A leftward excursion reads two cells before advancing one. A matching
# suffix of length one alone would be unsound.
two_cells = """BRD1 0LB---_0RC---_0RA--- R 0 1 - - 0
0 1 2 0 1 0 3
1
S A - 0
"""
run(two_cells)
run(two_cells.replace("1 2 0", "1 1 0"), error="loop read beyond")
# The following toy has inaccessible tile cycles. Only reached tiles may
# spend simulation budget.
run("""BRD1 1RB1RB_1LA1LA R 0 1 - - 0
1 1 1 0 0 2 4
2
X B - 0 A - 1
X B - 1 A - 1
""")
# First peel a nonempty cap, then take one unit twice, and finally
# apply the exact blank peel. The initial right side is all zeros.
peeling = """BRD1 0RA0RA R 0 0 - 0 2
3 1 1 0 1 3 4
3
P A 0 0
P A - 1
S A - 0
"""
run(peeling)
run(peeling.replace("3\nP A", "4\nP A").replace(
    "P A - 1", "S A - 1\nP A - 2"))
# A strip with empty crossing sequences is allowed when the walk turns
# back before the repeated region. Huge zero exponents stay compressed.
run("""BRD1 1RB1RB_0LA0LA R 0 0 - 0 1000000000000
1 1 1 0 0 2 4
1
R B 0 1 1 A 0 1
""")
run("""BRD1 1RB1RB_0LA0LA R 0 1 - - 0
0 1 1 0 0 0 2
1
X B - 0 A - 0
""", error="left suffix did not recur")
print(f"{cases} BRD1 smoke cases passed")
