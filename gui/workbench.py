"""CMPN403 desktop workbench. Run with python -m gui.workbench."""

from pathlib import Path
import sys

from PySide6.QtCore import QIODevice, QProcess, QSaveFile, QTimer, Qt
from PySide6.QtGui import QAction, QColor, QKeySequence
from PySide6.QtWidgets import (
    QApplication, QComboBox, QFileDialog, QFrame, QHBoxLayout, QHeaderView,
    QLabel, QLineEdit, QMainWindow, QMessageBox, QPlainTextEdit, QPushButton,
    QSplitter, QTabWidget, QTableWidget, QTableWidgetItem, QVBoxLayout, QWidget,
)

from .editor import CodeEditor
from .report import Diagnostic, Report, SYMBOL_COLUMNS, parse_report


ROOT = Path(__file__).resolve().parents[1]
COMPILER = ROOT / ("compiler.exe" if sys.platform == "win32" else "compiler")
EXAMPLES = {
    "Expressions & types": "expressions",
    "Control flow": "control_flow",
    "Functions & recursion": "functions",
    "Classes & constructors": "classes",
    "Combined program": "combined",
    "Semantic errors": "semantic_errors",
    "Class-related errors": "class_errors",
    "Syntax recovery": "block_recovery",
}
STARTER = """// CMPN403 · Compile a small program
int a = 10, b = 20;
int sum = a + b;
sum++;

class Counter {
    int value;
    Counter(int start) { value = start; }
    function int get() { return this.value; }
}

Counter counter = new Counter(sum);
int result = counter.get();
result++;
"""


def label(text, role=""):
    widget = QLabel(text)
    widget.setTextFormat(Qt.TextFormat.PlainText)
    if role:
        widget.setObjectName(role)
    return widget


def panel():
    frame = QFrame()
    frame.setObjectName("panel")
    layout = QVBoxLayout(frame)
    layout.setContentsMargins(14, 12, 14, 14)
    layout.setSpacing(10)
    return frame, layout


def table(headers, stretch_last=False):
    widget = QTableWidget(0, len(headers))
    widget.setHorizontalHeaderLabels(headers)
    widget.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
    widget.setSelectionBehavior(QTableWidget.SelectionBehavior.SelectRows)
    widget.setSelectionMode(QTableWidget.SelectionMode.SingleSelection)
    widget.setAlternatingRowColors(True)
    widget.setShowGrid(False)
    widget.verticalHeader().hide()
    widget.verticalHeader().setDefaultSectionSize(33)
    header = widget.horizontalHeader()
    header.setSectionResizeMode(QHeaderView.ResizeMode.Interactive)
    header.setStretchLastSection(stretch_last)
    return widget


def populate(widget, rows):
    widget.setUpdatesEnabled(False)
    try:
        widget.setSortingEnabled(False)
        widget.clearContents()
        widget.setRowCount(len(rows))
        for row, values in enumerate(rows):
            for column, value in enumerate(values):
                item = QTableWidgetItem(str(value))
                item.setToolTip(str(value))
                widget.setItem(row, column, item)
    finally:
        widget.setUpdatesEnabled(True)


def write_text(path, content):
    """Atomically replace a file, preserving it if writing fails."""
    output = QSaveFile(str(path))
    if not output.open(QIODevice.OpenModeFlag.WriteOnly):
        raise OSError(output.errorString())
    data = content.encode("utf-8")
    if output.write(data) != len(data):
        message = output.errorString()
        output.cancelWriting()
        raise OSError(message)
    if not output.commit():
        raise OSError(output.errorString())


def stylesheet(dark):
    bg, panel_bg, field, border, fg, muted, stripe, selected = (
        ("#0b1422", "#121f30", "#0f1a2a", "#2a394d", "#e6edf7", "#93a5bd", "#162438", "#354c7c")
        if dark else
        ("#edf1f7", "#ffffff", "#f8fafc", "#d5ddea", "#243248", "#65758a", "#f1f5fa", "#dbe4ff")
    )
    return f"""
    QWidget {{ background: {bg}; color: {fg}; font-family: 'Segoe UI'; font-size: 13px; }}
    QFrame#panel {{ background: {panel_bg}; border: 1px solid {border}; border-radius: 10px; }}
    QLabel {{ background: transparent; }}
    QLabel#brand {{ font-size: 22px; font-weight: 700; }}
    QLabel#muted {{ color: {muted}; }}
    QLabel#section {{ font-size: 15px; font-weight: 600; }}
    QLabel#metric {{ font-size: 13px; font-weight: 600; padding: 7px 10px; background: {field}; border-radius: 6px; }}
    QPushButton, QComboBox, QLineEdit {{
        padding: 7px 11px; border: 1px solid {border}; border-radius: 6px; background: {field};
    }}
    QPushButton:hover, QComboBox:hover {{ border-color: #8587f2; }}
    QPushButton:disabled {{ color: {muted}; }}
    QPushButton#primary {{ background: #625cdb; color: white; border: none; font-weight: 600; padding: 10px 20px; }}
    QPushButton#primary:hover {{ background: #7771f0; }}
    QPushButton#primary:disabled {{ background: {border}; color: {muted}; }}
    QPlainTextEdit, QTableWidget {{
        background: {field}; border: 1px solid {border}; border-radius: 6px;
        selection-background-color: {selected}; selection-color: {fg};
    }}
    QPlainTextEdit#editor {{ font-family: Consolas; font-size: 15px; }}
    QTableWidget {{ alternate-background-color: {stripe}; }}
    QHeaderView::section {{
        background: {panel_bg}; color: {muted}; border: none; border-bottom: 1px solid {border};
        padding: 8px; font-weight: 600;
    }}
    QTabWidget::pane {{ border: none; }}
    QTabBar::tab {{ padding: 9px 14px; color: {muted}; border-bottom: 2px solid transparent; }}
    QTabBar::tab:selected {{ color: {fg}; border-bottom: 2px solid #8587f2; font-weight: 600; }}
    QSplitter::handle {{ background: {bg}; }}
    QScrollBar:vertical {{ background: {field}; width: 11px; }}
    QScrollBar::handle:vertical {{ background: {border}; min-height: 24px; border-radius: 5px; }}
    QStatusBar {{ border-top: 1px solid {border}; color: {muted}; }}
    """


class Workbench(QMainWindow):
    def __init__(self, compiler=COMPILER):
        super().__init__()
        self.compiler = Path(compiler)
        self.path = None
        self.dark = True
        self.status_kind = None
        self.report: Report | None = None
        self.compiled_source = None
        self.pending_source = ""
        self.compiling = False
        self.process = QProcess(self)
        self.process.setWorkingDirectory(str(ROOT))
        self.process.started.connect(self.send_source)
        self.process.finished.connect(self.finish_compile)
        self.process.errorOccurred.connect(self.process_error)
        self.timer = QTimer(self)
        self.timer.setSingleShot(True)
        self.timer.timeout.connect(self.compile_timeout)
        self.timed_out = False

        self.setWindowTitle("CMPN403 Compiler Workbench")
        self.resize(1360, 850)
        self.setMinimumSize(900, 620)
        root = QWidget()
        self.setCentralWidget(root)
        layout = QVBoxLayout(root)
        layout.setContentsMargins(20, 16, 20, 12)
        layout.setSpacing(12)

        toolbar = QHBoxLayout()
        heading = QVBoxLayout()
        heading.setSpacing(2)
        heading.addWidget(label("Compiler Workbench", "brand"))
        heading.addWidget(label("CMPN403  /  Languages & Compilers", "muted"))
        toolbar.addLayout(heading)
        toolbar.addStretch()
        self.new_button = self.button(toolbar, "New", self.new_file)
        self.open_button = self.button(toolbar, "Open…", self.open_file)
        self.button(toolbar, "Save", self.save_file)
        self.examples = QComboBox()
        self.examples.addItems(["Examples…", *EXAMPLES])
        self.examples.activated.connect(self.load_example)
        toolbar.addWidget(self.examples)
        self.theme_button = self.button(toolbar, "Light mode", self.toggle_theme)
        self.compile_button = self.button(toolbar, "▶  Compile   F5", self.compile_source)
        self.compile_button.setObjectName("primary")
        layout.addLayout(toolbar)

        source_panel, source_layout = panel()
        source_header = QHBoxLayout()
        source_header.addWidget(label("Source editor", "section"))
        source_header.addStretch()
        self.filename = label("Untitled.txt", "muted")
        source_header.addWidget(self.filename)
        source_layout.addLayout(source_header)
        self.editor = CodeEditor()
        source_layout.addWidget(self.editor, 1)
        source_layout.addWidget(label("Ctrl+O  Open   ·   Ctrl+S  Save   ·   F5  Compile", "muted"))

        result_panel, result_layout = panel()
        result_header = QHBoxLayout()
        result_header.addWidget(label("Compilation results", "section"))
        result_header.addStretch()
        self.export_button = self.button(result_header, "Export…", self.export_report)
        self.export_button.setEnabled(False)
        result_layout.addLayout(result_header)
        self.result_status = label("Ready to compile", "section")
        result_layout.addWidget(self.result_status)
        metrics = QHBoxLayout()
        self.syntax_metric = label("–  Syntax errors", "metric")
        self.semantic_metric = label("–  Semantic errors", "metric")
        self.warning_metric = label("–  Warnings", "metric")
        for metric in (self.syntax_metric, self.semantic_metric, self.warning_metric):
            metrics.addWidget(metric, 1)
        result_layout.addLayout(metrics)
        self.tabs = QTabWidget()
        self.quads = table(("OP", "ARG 1", "ARG 2", "RESULT"))
        self.quads.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.Stretch)
        self.tabs.addTab(self.quads, "Quadruples")
        symbol_page = QWidget()
        symbol_layout = QVBoxLayout(symbol_page)
        symbol_layout.setContentsMargins(0, 8, 0, 0)
        filters = QHBoxLayout()
        self.search = QLineEdit()
        self.search.setPlaceholderText("Search symbols…")
        self.scope = QComboBox()
        self.scope.addItem("All scopes", None)
        self.search.textChanged.connect(self.filter_symbols)
        self.scope.currentIndexChanged.connect(self.filter_symbols)
        filters.addWidget(self.search, 1)
        filters.addWidget(self.scope)
        symbol_layout.addLayout(filters)
        self.symbols = table(SYMBOL_COLUMNS)
        for column, width in enumerate((52, 130, 100, 90, 66, 55, 104, 60, 68, 76, 120)):
            self.symbols.setColumnWidth(column, width)
        symbol_layout.addWidget(self.symbols)
        self.tabs.addTab(symbol_page, "Symbol table")
        self.raw = QPlainTextEdit()
        self.raw.setReadOnly(True)
        self.tabs.addTab(self.raw, "Raw output")
        result_layout.addWidget(self.tabs, 1)

        workspace = QSplitter(Qt.Orientation.Horizontal)
        workspace.addWidget(source_panel)
        workspace.addWidget(result_panel)
        workspace.setSizes([620, 720])
        workspace.setChildrenCollapsible(False)

        diagnostics_panel, diagnostics_layout = panel()
        diagnostic_header = QHBoxLayout()
        diagnostic_header.addWidget(label("Diagnostics", "section"))
        diagnostic_header.addStretch()
        self.diagnostic_count = label("Compile to inspect issues", "muted")
        diagnostic_header.addWidget(self.diagnostic_count)
        diagnostics_layout.addLayout(diagnostic_header)
        self.diagnostics = table(("SEVERITY", "LINE", "MESSAGE"), stretch_last=True)
        self.diagnostics.setColumnWidth(0, 115)
        self.diagnostics.setColumnWidth(1, 70)
        self.diagnostics.cellClicked.connect(self.jump_diagnostic)
        self.diagnostics.cellActivated.connect(self.jump_diagnostic)
        diagnostics_layout.addWidget(self.diagnostics)

        split = QSplitter(Qt.Orientation.Vertical)
        split.addWidget(workspace)
        split.addWidget(diagnostics_panel)
        split.setSizes([570, 185])
        split.setStretchFactor(0, 1)
        split.setChildrenCollapsible(False)
        layout.addWidget(split, 1)
        self.position = label("", "muted")
        self.statusBar().addPermanentWidget(self.position)
        self.editor.cursorPositionChanged.connect(self.update_position)
        self.editor.textChanged.connect(self.source_changed)
        self.editor.document().modificationChanged.connect(self.update_filename)
        for title, shortcut, callback in (
            ("New", "Ctrl+N", self.new_file), ("Open", "Ctrl+O", self.open_file),
            ("Save", "Ctrl+S", self.save_file), ("Save as", "Ctrl+Shift+S", self.save_as),
            ("Compile", "F5", self.compile_source),
        ):
            action = QAction(title, self)
            action.setShortcut(QKeySequence(shortcut))
            action.triggered.connect(callback)
            self.addAction(action)
        self.apply_theme()
        self.replace_source(STARTER)
        self.statusBar().showMessage("Ready")
        self.update_position()

    @staticmethod
    def button(layout, text, callback):
        widget = QPushButton(text)
        widget.setCursor(Qt.CursorShape.PointingHandCursor)
        widget.clicked.connect(callback)
        layout.addWidget(widget)
        return widget

    def apply_theme(self):
        self.setStyleSheet(stylesheet(self.dark))
        self.editor.set_dark(self.dark)
        self.theme_button.setText("Light mode" if self.dark else "Dark mode")
        if self.report and not self.compiling:
            self.source_changed()
        elif self.status_kind:
            self.set_status_color(self.status_kind)
        self.color_diagnostics()

    def toggle_theme(self):
        self.dark = not self.dark
        self.apply_theme()

    def update_position(self):
        cursor = self.editor.textCursor()
        self.position.setText(f"Line {cursor.blockNumber() + 1}, Col {cursor.positionInBlock() + 1}")

    def update_filename(self):
        name = self.path.name if self.path else "Untitled.txt"
        self.filename.setText(name + ("  •" if self.editor.document().isModified() else ""))

    def source_changed(self):
        if self.compiling:
            return
        if self.report and self.editor.source_text() != self.compiled_source:
            self.result_status.setText("Source changed · compile again")
            self.set_status_color("warning")
            self.export_button.setEnabled(False)
            self.diagnostics.setEnabled(False)
            self.diagnostic_count.setText("Previous compilation · recompile to navigate")
            self.statusBar().showMessage("Results are from the previous source revision")
        elif self.report:
            self.show_result_status()
            self.export_button.setEnabled(True)
            self.diagnostics.setEnabled(True)
            self.diagnostic_count.setText(f"{len(self.report.diagnostics)} issues"
                                          if self.report.diagnostics else "No problems detected")
            self.statusBar().showMessage(
                f"{len(self.report.quads)} quadruples  ·  {len(self.report.symbols)} symbols")

    def replace_source(self, source, path=None):
        self.clear_results()
        self.path = path
        self.editor.setPlainText(source)
        self.editor.document().setModified(False)
        self.update_filename()
        self.editor.setFocus()

    def confirm_discard(self):
        if not self.editor.document().isModified():
            return True
        answer = QMessageBox.question(self, "Unsaved changes", "Save changes to the source file?",
                                      QMessageBox.StandardButton.Save | QMessageBox.StandardButton.Discard |
                                      QMessageBox.StandardButton.Cancel)
        if answer == QMessageBox.StandardButton.Save:
            return self.save_file()
        return answer == QMessageBox.StandardButton.Discard

    def new_file(self):
        if not self.compiling and self.confirm_discard():
            self.replace_source("")

    def open_file(self):
        if self.compiling or not self.confirm_discard():
            return
        name, _ = QFileDialog.getOpenFileName(self, "Open source", str(ROOT), "Source files (*.txt);;All files (*)")
        if name:
            try:
                self.replace_source(Path(name).read_text(encoding="utf-8-sig"), Path(name))
            except (OSError, UnicodeError) as exc:
                QMessageBox.warning(self, "Open failed", str(exc))

    def save_file(self):
        return self.write_source(self.path) if self.path else self.save_as()

    def save_as(self):
        name, _ = QFileDialog.getSaveFileName(self, "Save source", str(self.path or ROOT / "program.txt"),
                                               "Source files (*.txt);;All files (*)")
        return self.write_source(Path(name)) if name else False

    def write_source(self, path):
        try:
            write_text(path, self.editor.source_text())
        except OSError as exc:
            QMessageBox.warning(self, "Save failed", str(exc))
            return False
        self.path = path
        self.editor.document().setModified(False)
        self.update_filename()
        self.statusBar().showMessage("Source saved", 3000)
        return True

    def load_example(self, index):
        self.examples.setCurrentIndex(0)
        if self.compiling or not index or not self.confirm_discard():
            return
        fixture = EXAMPLES[list(EXAMPLES)[index - 1]]
        path = ROOT / "tests" / "phase2" / "golden" / (fixture + ".txt")
        try:
            self.replace_source(path.read_text(encoding="utf-8"))
        except (OSError, UnicodeError) as exc:
            QMessageBox.warning(self, "Example unavailable", str(exc))
            return
        self.compile_source()

    def compile_source(self):
        if self.compiling or self.process.state() != QProcess.ProcessState.NotRunning:
            return
        if not self.compiler.is_file():
            self.show_failure("Compiler executable missing. Run build.bat (Windows) or make (Linux).")
            return
        self.pending_source = self.editor.source_text()
        self.clear_results()
        self.set_compiling(True)
        self.result_status.setText("Compiling…")
        self.statusBar().showMessage("Compiling source…")
        self.timed_out = False
        self.timer.start(15000)
        self.process.start(str(self.compiler), [])

    def set_compiling(self, compiling):
        self.compiling = compiling
        for widget in (self.compile_button, self.new_button, self.open_button, self.examples):
            widget.setEnabled(not compiling)

    def clear_results(self):
        self.report = None
        self.compiled_source = None
        self.export_button.setEnabled(False)
        self.result_status.setText("Ready to compile")
        self.result_status.setStyleSheet("")
        self.status_kind = None
        for metric, name in ((self.syntax_metric, "Syntax errors"), (self.semantic_metric, "Semantic errors"),
                             (self.warning_metric, "Warnings")):
            metric.setText("–  " + name)
        populate(self.quads, [])
        populate(self.symbols, [])
        self.scope.clear()
        self.scope.addItem("All scopes", None)
        self.search.clear()
        self.raw.clear()
        populate(self.diagnostics, [])
        self.diagnostics.setEnabled(False)
        self.diagnostic_count.setText("Compile to inspect issues")
        self.statusBar().showMessage("Ready")

    def send_source(self):
        self.process.write(self.pending_source.encode("utf-8"))
        self.process.closeWriteChannel()

    def compile_timeout(self):
        if self.compiling:
            self.timed_out = True
            self.process.kill()

    def process_error(self, error):
        if error == QProcess.ProcessError.FailedToStart:
            self.show_failure("Could not launch compiler: " + self.process.errorString())

    def finish_compile(self, exit_code, exit_status):
        self.timer.stop()
        stdout = bytes(self.process.readAllStandardOutput()).decode("utf-8", errors="replace")
        stderr = bytes(self.process.readAllStandardError()).decode("utf-8", errors="replace")
        if self.timed_out:
            self.show_failure("Compilation timed out after 15 seconds.")
        elif exit_status != QProcess.ExitStatus.NormalExit or exit_code not in (0, 1):
            self.show_failure(f"Compiler exited unexpectedly ({exit_code}).", stdout, stderr)
        else:
            try:
                report = parse_report(stdout, stderr)
            except ValueError as exc:
                self.show_failure(str(exc), stdout, stderr)
                return
            if (exit_code == 0) != (report.syntax + report.semantic == 0):
                self.show_failure("Compiler exit status disagrees with its report.", stdout, stderr)
                return
            self.show_report(report)

    def show_failure(self, message, stdout="", stderr=""):
        self.timer.stop()
        self.set_compiling(False)
        self.clear_results()
        self.result_status.setText("Compilation unavailable")
        self.set_status_color("error")
        self.raw.setPlainText(message + "\n" + stderr + stdout)
        self.set_diagnostics([Diagnostic("Compiler", None, message)])
        self.statusBar().showMessage(message)

    def show_report(self, report):
        self.report = report
        self.compiled_source = self.pending_source
        self.set_compiling(False)
        self.syntax_metric.setText(f"{report.syntax}  Syntax errors")
        self.semantic_metric.setText(f"{report.semantic}  Semantic errors")
        self.warning_metric.setText(f"{report.warnings}  Warnings")
        populate(self.quads, report.quads)
        self.raw.setPlainText(report.raw)
        self.scope.blockSignals(True)
        self.scope.clear()
        self.scope.addItem("All scopes", None)
        members = {row[9]: row[1] for row in report.symbols if row[9] != "0"}
        for scope_id in sorted({row[4] for row in report.symbols}, key=int):
            name = "Global" if scope_id == "0" else members.get(scope_id, "Block")
            self.scope.addItem(f"{name} · scope {scope_id}", scope_id)
        self.scope.blockSignals(False)
        self.filter_symbols()
        self.set_diagnostics(report.diagnostics)
        self.show_result_status()
        self.source_changed()

    def set_status_color(self, kind):
        self.status_kind = kind
        colors = {"success": ("#55d695", "#087446"), "warning": ("#f5c27a", "#92520a"),
                  "error": ("#f87171", "#b32635")}
        self.result_status.setStyleSheet(f"color: {colors[kind][0 if self.dark else 1]}; font-weight: 600;")

    def show_result_status(self):
        errors = self.report.syntax + self.report.semantic
        self.result_status.setText(
            f"✕  {errors} errors · incomplete output" if errors
            else "✓  Compilation successful"
        )
        self.set_status_color("error" if errors else "success")

    def filter_symbols(self):
        if self.report is None:
            return
        query = self.search.text().casefold()
        scope = self.scope.currentData()
        rows = [row for row in self.report.symbols
                if (scope is None or scope == row[4]) and query in " ".join(row).casefold()]
        populate(self.symbols, rows)

    def set_diagnostics(self, items):
        self.diagnostic_count.setText(f"{len(items)} issues" if items else "No problems detected")
        populate(self.diagnostics, [(item.severity, item.line or "—", item.message) for item in items])
        self.diagnostics.setEnabled(True)
        self.color_diagnostics()

    def color_diagnostics(self):
        for row in range(self.diagnostics.rowCount()):
            item = self.diagnostics.item(row, 0)
            if item.text() == "Warning":
                color = "#f5c27a" if self.dark else "#92520a"
            else:
                color = "#f87171" if self.dark else "#b32635"
            item.setForeground(QColor(color))

    def jump_diagnostic(self, row, _column):
        if (not self.report or self.editor.source_text() != self.compiled_source
                or not 0 <= row < len(self.report.diagnostics)):
            return
        issue = self.report.diagnostics[row]
        if issue.line:
            self.editor.go_to_line(issue.line)

    def export_report(self):
        if not self.report or self.editor.source_text() != self.compiled_source:
            return
        report = self.report
        name, _ = QFileDialog.getSaveFileName(self, "Export compilation report", str(ROOT / "report.txt"),
                                               "Text files (*.txt)")
        if name:
            try:
                destination = Path(name)
                if self.path and destination.resolve() == self.path.resolve():
                    QMessageBox.warning(self, "Choose another file", "Exporting here would replace the open source file.")
                    return
                write_text(destination, report.raw)
                self.statusBar().showMessage("Compilation report exported", 3000)
            except OSError as exc:
                QMessageBox.warning(self, "Export failed", str(exc))

    def closeEvent(self, event):
        if not self.confirm_discard():
            event.ignore()
            return
        if self.process.state() != QProcess.ProcessState.NotRunning:
            self.process.kill()
            self.process.waitForFinished(1000)
        event.accept()


def main():
    app = QApplication(sys.argv)
    app.setApplicationName("Compiler Workbench")
    window = Workbench()
    window.show()
    QTimer.singleShot(0, window.compile_source)
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
