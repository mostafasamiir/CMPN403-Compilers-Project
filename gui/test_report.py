import subprocess
import unittest
from pathlib import Path
import sys
import tempfile

from .report import SYMBOL_COLUMNS, parse_report, split_quad


ROOT = Path(__file__).resolve().parents[1]
COMPILER = ROOT / ("compiler.exe" if sys.platform == "win32" else "compiler")


class ReportTests(unittest.TestCase):
    def test_literal_delimiters(self):
        self.assertEqual(split_quad(r'(=, "a, \"b\" (c)", -, s)'),
                         ("=", r'"a, \"b\" (c)"', "-", "s"))
        self.assertEqual(split_quad("(=, ',', -, c)"), ("=", "','", "-", "c"))
        with self.assertRaises(ValueError):
            split_quad("(=, malformed)")

    @unittest.skipUnless(COMPILER.is_file(), "Build the compiler first")
    def test_every_golden_fixture(self):
        for fixture in sorted((ROOT / "tests/phase2/golden").glob("*.txt")):
            with self.subTest(fixture=fixture.name):
                result = subprocess.run([str(COMPILER), str(fixture)], capture_output=True,
                                        encoding="utf-8", errors="replace", timeout=10)
                report = parse_report(result.stdout, result.stderr)
                self.assertEqual(result.returncode, int(bool(report.syntax + report.semantic)))
                self.assertEqual(report.syntax, sum(d.severity == "Syntax" for d in report.diagnostics))
                self.assertEqual(report.semantic, sum(d.severity == "Semantic" for d in report.diagnostics))

    def test_invalid_report(self):
        with self.assertRaises(ValueError):
            parse_report("Unexpected output", "")

    def test_report_preserves_unicode_whitespace(self):
        source_literal = '"a\u0085b\u00a0c"'
        stdout = ("Syntax errors: 0\r\nSemantic errors: 0\r\nQuadruples\r\n"
                  f"(=, {source_literal}, -, value)\r\nSymbol table\r\n"
                  + " ".join(SYMBOL_COLUMNS) + "\r\n")
        self.assertEqual(parse_report(stdout, "").quads[0][1], source_literal)
        with self.assertRaises(ValueError):
            parse_report(stdout + "1 x variable int invalid 1 1 0 0 0 -\n", "")

    @unittest.skipUnless(COMPILER.is_file(), "Build the compiler first")
    def test_ctrl_z_is_not_end_of_input(self):
        source = b"int x = 1;\x1a int y = ;"
        with tempfile.TemporaryDirectory(dir=ROOT) as directory:
            path = Path(directory) / "source.txt"
            path.write_bytes(source)
            for args, input_data in (([], source), ([str(path)], None)):
                with self.subTest(args=args):
                    result = subprocess.run([str(COMPILER), *args], input=input_data,
                                            capture_output=True, timeout=10)
                    report = parse_report(result.stdout.decode(), result.stderr.decode())
                    self.assertEqual(result.returncode, 1)
                    self.assertGreater(report.syntax, 0)


if __name__ == "__main__":
    unittest.main()
