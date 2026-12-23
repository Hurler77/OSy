"""External tests (Python math/ctypes are not part of C solutions)."""
import ctypes
import math
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent


def library(number):
    lib = ctypes.CDLL(str(ROOT / f"libcontracts{number}.so"))
    lib.sin_integral.argtypes = [ctypes.c_float] * 3
    lib.sin_integral.restype = ctypes.c_float
    lib.pi.argtypes = [ctypes.c_int]
    lib.pi.restype = ctypes.c_float
    return lib


def run(program, commands, cwd=ROOT, check=True):
    return subprocess.run([str(ROOT / program)], input=commands, text=True,
                          capture_output=True, cwd=cwd, timeout=10, check=check)


def results(p):
    return [float(s.split(": ")[1]) for s in p.stdout.splitlines()
            if s.startswith("Result: ")]


def reference(a, b, step, trapezoids):
    a, b, step = [ctypes.c_float(x).value for x in (a, b, step)]
    n = int((b - a) / step)
    total = 0.0
    for i in range(n + 1):
        x = a + i * step
        h = min(step, b - x)
        if h <= 0:
            break
        total += h * ((math.sin(x) + math.sin(x + h)) / 2
                      if trapezoids else math.sin(x))
    return total


class LabTests(unittest.TestCase):
    def test_integral_reference(self):
        for v in (1, 2):
            lib = library(v)
            for a, b, e in [(0, math.pi, .1), (-1.5, 2.7, .23),
                            (0.25, 1.1, 2), (-4, -2, .07),
                            (999999, 1000000, .13)]:
                self.assertAlmostEqual(lib.sin_integral(a, b, e),
                                       reference(a, b, e, v == 2), delta=2e-6)

    def test_integral_zero_length(self):
        for v in (1, 2):
            self.assertEqual(library(v).sin_integral(2, 2, .1), 0)

    def test_trapezoid_accuracy(self):
        x = math.pi
        left = library(1).sin_integral(0, x, .1)
        trap = library(2).sin_integral(0, x, .1)
        self.assertLess(abs(trap - 2), abs(left - 2))
        self.assertAlmostEqual(trap, 2, delta=.002)

    def test_pi_formulas(self):
        for k in (1, 2, 5, 100, 10000):
            expected1 = 4 * math.fsum((-1)**i / (2*i+1) for i in range(k))
            expected2 = 2 * math.prod((2*i/(2*i-1))*(2*i/(2*i+1))
                                      for i in range(1, k+1))
            self.assertAlmostEqual(library(1).pi(k), expected1, delta=3e-7)
            self.assertAlmostEqual(library(2).pi(k), expected2, delta=3e-7)

    def test_pi_convergence(self):
        for v in (1, 2):
            self.assertAlmostEqual(library(v).pi(100000), math.pi, delta=2e-5)

    def test_invalid_contract_arguments(self):
        for v in (1, 2):
            lib = library(v)
            for a, b, e in [(0, 1, 0), (1, 0, .1), (0, 1, -1),
                            (0, 1, 1e-10), (-2000000, 0, 1),
                            (float("nan"), 1, 1), (0, float("inf"), 1)]:
                self.assertTrue(math.isnan(lib.sin_integral(a, b, e)))
            for k in (0, -1, 10000001):
                self.assertTrue(math.isnan(lib.pi(k)))

    def test_program1_linked(self):
        p = run("program1", "1 0 3.14159265 .1\n2 5\n")
        values = results(p)
        self.assertEqual(len(values), 2)
        self.assertAlmostEqual(values[0], library(1).sin_integral(0, math.pi, .1))
        self.assertAlmostEqual(values[1], library(1).pi(5))
        self.assertIn("Implementation 1", p.stdout)

    def test_program1_cannot_switch(self):
        p = run("program1", "2 5\n0\n2 5\n")
        self.assertEqual(results(p)[0], results(p)[1])
        self.assertIn("only available in program2", p.stderr)

    def test_program2_switch_twice(self):
        p = run("program2", "1 0 3.14159265 .1\n2 5\n0\n1 0 3.14159265 .1\n2 5\n0\n2 5\n")
        values = results(p)
        self.assertEqual(len(values), 5)
        for actual, expected in zip(values, [
            library(1).sin_integral(0, math.pi, .1), library(1).pi(5),
            library(2).sin_integral(0, math.pi, .1), library(2).pi(5),
            library(1).pi(5),
        ]):
            self.assertAlmostEqual(actual, expected)
        self.assertIn("Implementation 2", p.stdout)
        self.assertEqual(p.stdout.count("Implementation 1"), 2)

    def test_invalid_commands_continue(self):
        p = run("program2", "1 0 3 0\n2 0\n1 2\nxyz\n2 5")
        self.assertEqual(len(results(p)), 1)
        self.assertEqual(p.stderr.count("Error:"), 4)

    def test_long_line_continue(self):
        p = run("program2", "x"*600 + "\n2 5\n")
        self.assertIn("oversized command", p.stderr)
        self.assertEqual(len(results(p)), 1)

    def test_linked_start_failure(self):
        with tempfile.TemporaryDirectory() as d:
            executable = Path(d) / "program1"
            shutil.copy2(ROOT / "program1", executable)
            p = subprocess.run([str(executable)], input="2 5\n", text=True,
                               capture_output=True, timeout=10)
            self.assertNotEqual(p.returncode, 0)
            self.assertIn("libcontracts1.so", p.stderr)
            self.assertNotIn("Implementation 1", p.stdout)

    def test_dynamic_start_failure(self):
        with tempfile.TemporaryDirectory() as d:
            p = run("program2", "2 5\n", Path(d), check=False)
            self.assertEqual(p.returncode, 1)
            self.assertIn("dlopen", p.stderr)

    def test_failed_switch_preserves_library(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            shutil.copy(ROOT / "libcontracts1.so", d)
            p = run("program2", "2 5\n0\n2 5\n", d)
            self.assertIn("dlopen", p.stderr)
            self.assertEqual(results(p)[0], results(p)[1])
            self.assertNotIn("Implementation 2", p.stdout)

    def test_missing_symbol_preserves_library(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            shutil.copy(ROOT / "libcontracts1.so", d)
            stub = d / "stub.c"
            stub.write_text("float pi(int k) { return (float)k; }\n")
            subprocess.run(["cc", "-shared", "-fPIC", str(stub),
                            "-o", str(d / "libcontracts2.so")], check=True)
            p = run("program2", "2 5\n0\n2 5\n", d)
            self.assertIn("dlsym", p.stderr)
            self.assertEqual(results(p)[0], results(p)[1])

    def test_elf_dependencies(self):
        if not shutil.which("readelf") or not shutil.which("nm"):
            self.skipTest("binutils not available")
        p1 = subprocess.check_output(["readelf", "-d", str(ROOT / "program1")], text=True)
        p2 = subprocess.check_output(["readelf", "-d", str(ROOT / "program2")], text=True)
        self.assertIn("libcontracts1.so", p1)
        self.assertNotIn("libcontracts1.so", p2)
        self.assertNotIn("libcontracts2.so", p2)
        for v in (1, 2):
            symbols = subprocess.check_output(
                ["nm", "-D", "--defined-only", str(ROOT / f"libcontracts{v}.so")],
                text=True)
            self.assertIn(" T pi", symbols)
            self.assertIn(" T sin_integral", symbols)


if __name__ == "__main__":
    unittest.main(verbosity=2)
