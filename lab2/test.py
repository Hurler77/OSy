"""External correctness tests, not part of the C application."""
import random
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def run(args, data=None, check=True):
    return subprocess.run(
        [str(ROOT / "timsort"), *args], input=data, text=True,
        capture_output=True, timeout=30, check=check, cwd=ROOT,
    )


class TimSortTests(unittest.TestCase):
    def assert_sorted(self, values, threads):
        args = ["--size", str(len(values)), "--input", "--print"]
        args += ["--seq"] if threads == 0 else ["--threads", str(threads)]
        p = run(args, " ".join(map(str, values)) + "\n")
        result = next(s[6:] for s in p.stdout.splitlines() if s.startswith("ARRAY="))
        self.assertEqual(list(map(int, result.split())), sorted(values))
        self.assertIn("OK\n", p.stdout)

    def test_examples(self):
        for p in (0, 1, 2, 4, 9):
            self.assert_sorted([9, -1, 5, 5, 0, -2147483648, 2147483647], p)

    def test_single_value(self):
        for p in (0, 4):
            self.assert_sorted([42], p)

    def test_already_sorted(self):
        for p in (0, 3):
            self.assert_sorted(list(range(300)), p)

    def test_reverse(self):
        for p in (0, 3):
            self.assert_sorted(list(range(900, -1, -1)), p)

    def test_equal_values(self):
        for p in (0, 8):
            self.assert_sorted([11] * 1000, p)

    def test_many_threads_small_array(self):
        self.assert_sorted([7, -2, 1], 128)

    def test_boundaries_and_random(self):
        rng = random.Random(2026)
        for n in (2, 31, 32, 63, 64, 65, 127, 128, 129, 999, 4097, 10000):
            values = [rng.randrange(-1000, 1001) for _ in range(n)]
            for p in (0, 1, 3, 7):
                self.assert_sorted(values, p)

    def test_natural_runs_and_gallop(self):
        a = list(range(500, 1000)) + list(range(0, 500))
        a += list(range(2000, 1000, -1)) + [1000] * 120
        for p in (0, 2, 7):
            self.assert_sorted(a, p)

    def test_bad_size(self):
        self.assertNotEqual(run(["--size", "0"], check=False).returncode, 0)

    def test_bad_thread_count(self):
        for p in ("0", "1025", "x"):
            self.assertNotEqual(run(["--size", "10", "--threads", p], check=False).returncode, 0)

    def test_bad_input(self):
        for s in ("1 2 x", "1 2", "1 2 2147483648"):
            self.assertNotEqual(run(["--size", "3", "--input"], s, check=False).returncode, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
