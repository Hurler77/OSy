"""Integration tests; Python is not part of the C solution."""
from pathlib import Path
import subprocess
import os
import signal
import time
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent
SHM = Path("/dev/shm")

def ipc_names(pid):
    prefix = f"os3_{pid}_"
    return sorted(p.name for p in SHM.iterdir()
                  if p.name.startswith(prefix) or p.name.startswith("sem." + prefix))

def wait_for(predicate, seconds=5):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if predicate(): return True
        time.sleep(0.02)
    return False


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
            names = [line.split(": ", 1)[1] for line in p.stdout.splitlines()
                     if line.startswith(("SHM: ", "REQ: ", "ACK: "))]
            if SHM.is_dir():
                for name in names:
                    self.assertFalse((SHM / name[1:]).exists())
                    self.assertFalse((SHM / ("sem." + name[1:])).exists())
            return p, result

    def test_empty_input(self):
        p, result = self.run_parent("")
        self.assertEqual(p.returncode, 0)
        self.assertEqual(result, "")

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
        self.assertIn("child I/O or protocol failed", p.stderr)


    def test_token_crosses_block_boundary(self):
        p, result = self.run_parent(" " * 4095 + "12.5 2.5\n")
        self.assertEqual(p.returncode, 0)
        self.assertEqual(result, "5\n")

    def test_concurrent_instances(self):
        if not SHM.is_dir():
            self.skipTest("Linux /dev/shm not available")
        with tempfile.TemporaryDirectory() as temp:
            paths = [Path(temp) / "one.txt", Path(temp) / "two.txt"]
            processes = [subprocess.Popen(
                ["./parent"], cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=subprocess.PIPE, text=True,
            ) for _ in paths]
            try:
                for p, path, command in zip(processes, paths, ["100 2 5", "81 3 3"]):
                    p.stdin.write(f"{path}\n{command}\n")
                    p.stdin.flush()
                self.assertTrue(wait_for(lambda: all(
                    path.exists() and path.stat().st_size > 0 for path in paths)))
                a, b = [ipc_names(p.pid) for p in processes]
                self.assertEqual(len(a), 3)
                self.assertEqual(len(b), 3)
                self.assertFalse(set(a) & set(b))
                print("Concurrent named objects:", a, b)
                for p in processes:
                    p.stdin.close()
                    p.stdin = None
                for p in processes:
                    out, err = p.communicate(timeout=10)
                    self.assertEqual(p.returncode, 0, err)
                    self.assertIn("OK", out)
                    self.assertEqual(ipc_names(p.pid), [])
                self.assertEqual(paths[0].read_text(), "10\n")
                self.assertEqual(paths[1].read_text(), "9\n")
            finally:
                for p in processes:
                    if p.poll() is None:
                        p.terminate()
                        p.communicate(timeout=10)

    def test_signal_cleanup(self):
        if not SHM.is_dir():
            self.skipTest("Linux /dev/shm not available")
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "one.txt"
            p = subprocess.Popen(
                ["./parent"], cwd=ROOT, stdin=subprocess.PIPE,
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            )
            try:
                p.stdin.write(f"{path}\n20 2\n")
                p.stdin.flush()
                self.assertTrue(wait_for(lambda: path.exists() and path.stat().st_size > 0))
                self.assertEqual(len(ipc_names(p.pid)), 3)
                p.send_signal(signal.SIGTERM)
                p.communicate(timeout=10)
                self.assertEqual(p.returncode, 1)
                self.assertEqual(ipc_names(p.pid), [])
            finally:
                if p.poll() is None:
                    p.terminate()
                    p.communicate(timeout=10)

    def test_exec_error_cleanup(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "result.txt"
            # ./child is intentionally absent in the working directory.
            p = subprocess.run(
                [str(ROOT / "parent")], cwd=temp, input=f"{path}\n1 2\n",
                text=True, capture_output=True, timeout=5,
            )
            self.assertEqual(p.returncode, 1)
            self.assertIn("execv failed", p.stderr)
            if SHM.is_dir():
                for line in p.stdout.splitlines():
                    if line.startswith(("SHM: ", "REQ: ", "ACK: ")):
                        name = line.split(": ", 1)[1][1:]
                        self.assertFalse((SHM / name).exists())
                        self.assertFalse((SHM / ("sem." + name)).exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
