"""Exercise the CLI, including false-positive controls and output isolation."""
from pathlib import Path
import csv
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SEARCH, CHECK = ROOT/"build/search", ROOT/"build/check"
WRAPPER = ROOT/"bb-return"
GROW = "0RB1LA_1LA1RB"


def invoke(*args, expected=0, timeout=30):
    r = subprocess.run([str(x) for x in args], text=True, capture_output=True, timeout=timeout)
    if r.returncode != expected:
        raise AssertionError((args, r.returncode, r.stdout[:500], r.stderr[:800]))
    return r


class Pipeline(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.work = Path(work.name)

    def test_return_types(self):
        for i, (table, side, change) in enumerate((
                (GROW, "R", "gain=1"),
                ("0LB1RA_1RA1LB", "L", "gain=1"),
                ("0RA0RA", "R", "shift=1"),
                ("1LB1LB_1RA1RA", "L", "shift=0"),
                ("1RB0RB_0LA1RZ", "R", "shift=0"),
                ("1RB0RB_0LAHHH", "R", "shift=0"),
                ("1RB1RA_1LA1RZ", "R", "shift=2"))):
            with self.subTest(table=table):
                f = self.work/f"test{i}.cert"
                result = invoke(SEARCH, table, "-o", f, "--sample", 2000)
                self.assertEqual(result.stdout, "")
                self.assertIn("CANDIDATE", result.stderr)
                check = invoke(CHECK, f, table)
                self.assertIn("PASS nonhalting "+table, check.stdout)
                self.assertIn("side="+side, check.stdout)
                self.assertIn(change, check.stdout)

    def test_champions(self):
        # The halt opcode is excluded by this program's defined_steps field.
        for table, count in (("1RZ---", 1), ("1RB1LB_1LA1RZ", 6),
                             ("1RB1RZ_1LB0RC_1LC1LA", 21),
                             ("1RB1LB_1LA0LC_1RZ1LD_1RD0RA", 107),
                             ("1RB1LC_1RC1RB_1RD0LE_1LA1LD_1RZ0LA", 47176870)):
            with self.subTest(table=table):
                f = self.work/"must-not-exist"
                result = invoke(SEARCH, table, "-o", f, expected=3)
                self.assertIn(f"HALTED defined_steps={count-1} ", result.stderr)
                self.assertFalse(f.exists())

    def test_no_overwrites(self):
        f = self.work/"claimed.cert"
        f.write_text("unchanged", encoding="ascii")
        invoke(SEARCH, GROW, "-o", f, expected=2)
        self.assertEqual(f.read_text(), "unchanged")

    def test_unknown(self):
        cert = self.work/"none.cert"
        r = invoke(SEARCH, GROW, "--events", 1, "-o", cert, expected=1)
        self.assertIn("UNKNOWN", r.stderr)
        self.assertFalse(cert.exists())
        invoke(SEARCH, GROW, "--pick", 512, expected=2)
        invoke(SEARCH, GROW, "--events", "-1", expected=2)
        invoke(SEARCH, "1RC---_------", expected=2)

    def test_batch(self):
        source = self.work/"machines.txt"
        source.write_text(f"# two rows\n{GROW} # example\n\n1RZ---\n", encoding="utf-8")
        out = self.work/"evidence"
        invoke(WRAPPER, "--input", source, "--out", out)
        with (out/"summary.tsv").open() as data:
            rows = list(csv.DictReader(data, delimiter="\t"))
        self.assertEqual([x["line"] for x in rows], ["2", "4"])
        self.assertEqual([x["result"] for x in rows], ["REPLAYED_NONHALT", "HALTED"])
        cert = out/rows[0]["certificate"]
        self.assertIn("gain=1", invoke(CHECK, cert, GROW).stdout)
        self.assertEqual((out/rows[0]["frame"]).read_text(), "BRL1 "+GROW+" R 8 1 A - 5 0\n")
        self.assertFalse(rows[1]["frame"])
        invoke(CHECK, cert, "0RB1LA_0LA1RB", expected=1)
        out2 = self.work/"only"
        invoke(WRAPPER, "--input", source, "--row", 2, "--out", out2, "--events", 1)
        self.assertIn("UNKNOWN", (out2/"summary.tsv").read_text())
        self.assertFalse(list(out2.glob("*.cert")))
        invoke(WRAPPER, "--input", source, "--out", out2, expected=1)
        source.write_text(f"{GROW}\ninvalid\n", encoding="ascii")
        invoke(WRAPPER, "--input", source, "--out", self.work/"mixed", expected=2)

    def test_public_patterns(self):
        for name, face in [("231", "R"), ("254", "L"), ("403", "R")]:
            table = (ROOT/f"examples/{name}.tm").read_text().strip()
            r = invoke(SEARCH, table, "--events", 5000, expected=1)
            self.assertIn(f"selected {face} ", r.stderr)
            self.assertIn("events=5000", r.stderr)
            self.assertNotIn("blocks=0 cut=", r.stderr)


if __name__ == "__main__":
    unittest.main()
