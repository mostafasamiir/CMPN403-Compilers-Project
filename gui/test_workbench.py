"""Headless smoke tests of the desktop interface and real compiler."""

import os
import unittest
from pathlib import Path
import tempfile
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication
from PySide6.QtTest import QTest
from PySide6.QtCore import Qt

from .workbench import Workbench, COMPILER, ROOT


@unittest.skipUnless(COMPILER.is_file(), "Build the compiler first")
class WorkbenchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def setUp(self):
        self.window = Workbench()
        self.window.show()

    def tearDown(self):
        self.window.editor.document().setModified(False)
        self.window.close()

    def compile(self, source):
        self.window.replace_source(source)
        self.window.compile_source()
        return self.wait_report()

    def wait_report(self):
        for _ in range(300):
            QTest.qWait(20)
            if self.window.compile_button.isEnabled():
                break
        self.assertTrue(self.window.compile_button.isEnabled())
        self.assertIsNotNone(self.window.report, self.window.raw.toPlainText())
        return self.window.report

    def test_compiler_and_filters(self):
        report = self.compile("int x = 1;\n{ int y = x; y++; }\nx++;")
        self.assertEqual(report.semantic + report.syntax, 0)
        self.assertEqual(self.window.quads.rowCount(), len(report.quads))
        self.assertEqual(self.window.symbols.rowCount(), 2)
        self.window.scope.setCurrentIndex(1)
        self.assertEqual(self.window.symbols.rowCount(), 1)
        self.window.search.setText("missing")
        self.assertEqual(self.window.symbols.rowCount(), 0)
        self.window.search.clear()
        self.window.toggle_theme()
        self.assertFalse(self.window.dark)

    def test_error_navigation_and_stale_report(self):
        report = self.compile("int x;\nx++;")
        self.assertEqual(report.semantic, 1)
        self.window.jump_diagnostic(0, 0)
        self.assertEqual(self.window.editor.textCursor().blockNumber(), 1)
        self.window.editor.insertPlainText("// changed")
        self.assertFalse(self.window.export_button.isEnabled())
        self.assertIn("Source changed", self.window.result_status.text())
        self.assertFalse(self.window.diagnostics.isEnabled())
        self.window.editor.undo()
        self.assertTrue(self.window.diagnostics.isEnabled())
        self.assertTrue(self.window.export_button.isEnabled())

    def test_new_file_clears_old_results(self):
        self.compile("int x;\nx++;")
        self.window.new_file()
        self.assertIsNone(self.window.report)
        self.assertEqual(self.window.diagnostics.rowCount(), 0)
        self.assertEqual(self.window.quads.rowCount(), 0)
        self.assertFalse(self.window.export_button.isEnabled())

    def test_compile_in_progress_and_changed_source(self):
        self.window.replace_source("int old = 1;")
        self.window.compile_source()
        self.assertFalse(self.window.examples.isEnabled())
        self.window.new_file()
        self.assertEqual(self.window.editor.source_text(), "int old = 1;")
        self.window.editor.insertPlainText("// revised\n")
        report = self.wait_report()
        self.assertEqual(report.semantic, 0)
        self.assertIn("Source changed", self.window.result_status.text())
        self.assertFalse(self.window.export_button.isEnabled())
        self.assertTrue(self.window.examples.isEnabled())

    def test_unicode_and_save_export(self):
        source = 'string value = "a\u00a0b\u0085c";'
        report = self.compile(source)
        self.assertEqual(report.quads[0][1], '"a\u00a0b\u0085c"')
        with tempfile.TemporaryDirectory(dir=ROOT) as directory:
            original = Path(directory) / "source.txt"
            exported = Path(directory) / "report.txt"
            self.assertTrue(self.window.write_source(original))
            self.assertEqual(original.read_text(encoding="utf-8"), source)
            with patch("gui.workbench.QFileDialog.getSaveFileName", return_value=(str(original), "")), \
                 patch("gui.workbench.QMessageBox.warning") as warning:
                self.window.export_report()
                warning.assert_called_once()
            self.assertEqual(original.read_text(encoding="utf-8"), source)
            with patch("gui.workbench.QFileDialog.getSaveFileName", return_value=(str(exported), "")):
                self.window.export_report()
            self.assertIn('a\u00a0b\u0085c', exported.read_text(encoding="utf-8"))

    def test_selected_tab_and_backtab(self):
        editor = self.window.editor
        source = "int x = 1;\nx++;"
        self.window.replace_source(source)
        editor.selectAll()
        QTest.keyClick(editor, Qt.Key.Key_Tab)
        self.assertEqual(editor.source_text(), "    int x = 1;\n    x++;")
        QTest.keyClick(editor, Qt.Key.Key_Backtab)
        self.assertEqual(editor.source_text(), source)
        editor.undo()
        self.assertEqual(editor.source_text(), "    int x = 1;\n    x++;")
        editor.undo()
        self.assertEqual(editor.source_text(), source)

    def test_line_number_gutter_resizes(self):
        self.window.replace_source("int x;")
        old_width = self.window.editor.gutter.width()
        self.window.replace_source("\n" * 120)
        self.assertGreater(self.window.editor.gutter.width(), old_width)
        self.assertEqual(self.window.editor.gutter.width(), self.window.editor.gutter_width())

    def test_highlighter_indexes_unicode_and_floats(self):
        editor = self.window.editor
        self.window.replace_source('string a = "😀"; float b = 1.;')
        editor.highlighter.rehighlight()
        formats = editor.document().firstBlock().layout().formats()
        number = next(span for span in formats if span.format == editor.highlighter.formats["number"])
        self.assertEqual(number.length, 2)
        self.assertEqual(number.start, len('string a = "😀"; float b = '.encode("utf-16-le")) // 2)

    def test_missing_compiler_recovery(self):
        self.window.compiler = ROOT / "missing-compiler"
        self.window.compile_source()
        self.assertIn("unavailable", self.window.result_status.text())
        self.assertIsNone(self.window.report)
        self.assertEqual(self.window.scope.count(), 1)
        self.assertTrue(self.window.compile_button.isEnabled())
        self.window.compiler = COMPILER
        self.assertEqual(self.compile("int x=1;").semantic, 0)


if __name__ == "__main__":
    unittest.main()
