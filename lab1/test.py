"""Integration tests; Python is not part of the C solution."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent


class LabTests(unittest.TestCase):
    def run_parent(self, commands, filename=None):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "output file.txt"
            if filename is not None:
                path = Path(filename)
            p = subprocess.run(
                ["./parent"], cwd=ROOT, input=f"{path}\n{commands}",
                text=True, capture_output=True, timeout=10,
            )
            result = path.read_text() if path.is_file() and filename is None else ""
            return p, result

    def test_float_division(self):
        p, result = self.run_parent("100 2 5\n-20 2.5 2\n3 2\n0 4\n7\n")
        self.assertEqual(p.returncode, 0)
        self.assertEqual(result, "10\n-4\n1.5\n0\n7\n")

    def test_zero_stops_both(self):
        p, result = self.run_parent("20 2\n10 0.0\n100 2\n")
        self.assertEqual(p.returncode, 2)
        self.assertIn("division by zero", p.stderr)
        self.assertEqual(result, "10\n")

    def test_negative_zero(self):
        p, result = self.run_parent("1 -0.0\n")
        self.assertEqual(p.returncode, 2)
        self.assertEqual(result, "")

    def test_eof_without_newline(self):
        p, result = self.run_parent("12 2")
        self.assertEqual(p.returncode, 0)
        self.assertEqual(result, "6\n")

    def test_many_numbers(self):
        p, result = self.run_parent("25 " + "1 " * 20000 + "\n")
        self.assertEqual(p.returncode, 0)
        self.assertEqual(result, "25\n")

    def test_bad_line(self):
        p, result = self.run_parent("\n12 abc\n10 2\n")
        self.assertEqual(p.returncode, 0)
        self.assertEqual(p.stderr.count("invalid number"), 2)
        self.assertEqual(result, "5\n")

    def test_scientific_notation(self):
        p, result = self.run_parent("1.2e3 2e+2\n1e-8 1\n")
        self.assertEqual(p.returncode, 0)
        values = [float(x) for x in result.splitlines()]
        self.assertEqual(values[0], 6)
        self.assertAlmostEqual(values[1], 1e-8, delta=1e-15)

    def test_overflow(self):
        p, result = self.run_parent("1e38 1e-20\n12 4\n")
        self.assertEqual(p.returncode, 0)
        self.assertIn("outside float range", p.stderr)
        self.assertEqual(result, "3\n")

    def test_open_error(self):
        p, _ = self.run_parent("1 2\n", "/")
        self.assertEqual(p.returncode, 1)
        self.assertIn("open output file", p.stderr)

    def test_write_error(self):
        if not Path("/dev/full").exists():
            self.skipTest("Linux /dev/full is unavailable")
        p, _ = self.run_parent("1 2\n", "/dev/full")
        self.assertEqual(p.returncode, 1)
        self.assertIn("child I/O failed", p.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
