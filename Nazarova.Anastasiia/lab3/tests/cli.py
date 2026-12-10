import math
import os
from pathlib import Path
import subprocess
import sys
import unittest


BINARY = str(Path(sys.argv.pop(1)).resolve())
CPUS = os.sysconf("SC_NPROCESSORS_ONLN")


class ProgramTests(unittest.TestCase):
    def run_program(self, *args):
        return subprocess.run([BINARY, *map(str, args)], text=True, capture_output=True, timeout=60)

    def test_combinations_and_table(self):
        limit = min(CPUS, 4)
        result = self.run_program("--items", 103, "--runs", 2, "--threads", limit)
        self.assertEqual(result.returncode, 0, result.stderr)
        rows = [line.split("\t") for line in result.stdout.splitlines()[2:]]
        expected = set()
        for writers in range(limit + 1):
            for readers in range(limit + 1 - writers):
                if writers + readers == 0:
                    continue
                for thread in range(1, writers + 1):
                    expected.add((writers, readers, f"W{thread}"))
                for thread in range(1, readers + 1):
                    expected.add((writers, readers, f"R{thread}"))
        actual = set()
        for row in rows:
            self.assertEqual(len(row), 7)
            writers, readers = int(row[1]), int(row[2])
            actual.add((writers, readers, row[3]))
            for value in row[4:6]:
                self.assertTrue(math.isfinite(float(value)) and float(value) >= 0)
            self.assertEqual(row[6], "OK")
        self.assertEqual(actual, expected)
        self.assertEqual(len(rows), len(expected))

    def test_custom_limits(self):
        limit = min(CPUS, 3)
        result = self.run_program("--items", 1, "--runs", 2, "--threads", limit,
                                  "--writers", 1, "--readers", 2)
        self.assertEqual(result.returncode, 0, result.stderr)
        for line in result.stdout.splitlines()[2:]:
            row = line.split("\t")
            self.assertLessEqual(int(row[1]), 1)
            self.assertLessEqual(int(row[2]), 2)
            self.assertLessEqual(int(row[1]) + int(row[2]), limit)

    def test_invalid_arguments(self):
        cases = [[], ["--items"], ["--items", "x", "--runs", 2],
                 ["--items", -1, "--runs", 2], ["--items", 0, "--runs", 2],
                 ["--items", 10, "--runs", 1], ["--items", 2**64, "--runs", 2],
                 ["--items", 10, "--runs", 2, "--threads", CPUS + 1],
                 ["--items", 10, "--runs", 2, "--unknown", 1],
                 ["--items", 10, "--runs", 2, "--writers", CPUS + 1]]
        for args in cases:
            with self.subTest(args=args):
                result = self.run_program(*args)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("Ошибка:", result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
