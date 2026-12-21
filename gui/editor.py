"""Source editor with line numbers, syntax highlighting, and indentation."""

import re

from PySide6.QtCore import QRect, QSize, Qt
from PySide6.QtGui import QColor, QFont, QPainter, QSyntaxHighlighter, QTextCharFormat, QTextCursor
from PySide6.QtWidgets import QPlainTextEdit, QTextEdit, QWidget


class Highlighter(QSyntaxHighlighter):
    TOKENS = re.compile(
        r'(?P<comment>//.*|/\*)|(?P<string>"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\')'
        r'|(?P<keyword>\b(?:int|float|char|string|bool|const|if|then|else|while|repeat|until|for|'
        r'switch|case|default|break|continue|return|function|class|new|this|true|false)\b)'
        r'|(?P<number>(?<![A-Za-z0-9_])(?:[0-9]+\.[0-9]*|\.[0-9]+|[0-9]+)(?:[eE][+-]?[0-9]+)?)'
    )

    def __init__(self, document):
        super().__init__(document)
        self.set_dark(True)

    def set_dark(self, dark):
        colors = (
            {"comment": "#8295aa", "string": "#a7d8a0", "keyword": "#b4adff", "number": "#f5c27a"}
            if dark else
            {"comment": "#687989", "string": "#287149", "keyword": "#5145aa", "number": "#a95c09"}
        )
        self.formats = {}
        for kind, color in colors.items():
            fmt = QTextCharFormat()
            fmt.setForeground(QColor(color))
            if kind == "keyword":
                fmt.setFontWeight(QFont.Weight.DemiBold)
            self.formats[kind] = fmt
        self.rehighlight()

    def highlightBlock(self, text):
        # Qt indexes text in UTF-16 code units, Python in code points.
        offsets = [0]
        for char in text:
            offsets.append(offsets[-1] + (2 if ord(char) > 0xffff else 1))

        def format_range(start, end, kind):
            self.setFormat(offsets[start], offsets[end] - offsets[start], self.formats[kind])

        self.setCurrentBlockState(0)
        pos = 0
        if self.previousBlockState() == 1:
            end = text.find("*/")
            if end < 0:
                format_range(0, len(text), "comment")
                self.setCurrentBlockState(1)
                return
            pos = end + 2
            format_range(0, pos, "comment")
        while match := self.TOKENS.search(text, pos):
            kind = match.lastgroup
            end = match.end()
            if match.group() == "/*":
                closing = text.find("*/", end)
                if closing < 0:
                    self.setCurrentBlockState(1)
                    end = len(text)
                else:
                    end = closing + 2
            format_range(match.start(), end, kind)
            pos = end


class LineNumbers(QWidget):
    def __init__(self, editor):
        super().__init__(editor)
        self.editor = editor

    def sizeHint(self):
        return QSize(self.editor.gutter_width(), 0)

    def paintEvent(self, event):
        self.editor.paint_numbers(event)


class CodeEditor(QPlainTextEdit):
    def __init__(self):
        super().__init__()
        self.setObjectName("editor")
        self.setFont(QFont("Consolas", 12))
        self.setLineWrapMode(QPlainTextEdit.LineWrapMode.NoWrap)
        self.setTabStopDistance(4 * self.fontMetrics().horizontalAdvance(" "))
        self.gutter = LineNumbers(self)
        self.highlighter = Highlighter(self.document())
        self.dark = True
        self.blockCountChanged.connect(self.resize_gutter)
        self.updateRequest.connect(self.update_gutter)
        self.cursorPositionChanged.connect(self.highlight_line)
        self.resize_gutter()
        self.highlight_line()

    def gutter_width(self):
        return 24 + self.fontMetrics().horizontalAdvance("9") * len(str(max(1, self.blockCount())))

    def resize_gutter(self):
        self.setViewportMargins(self.gutter_width(), 0, 0, 0)
        self.position_gutter()

    def position_gutter(self):
        area = self.contentsRect()
        self.gutter.setGeometry(QRect(area.left(), area.top(), self.gutter_width(), area.height()))

    def update_gutter(self, rect, dy):
        if dy:
            self.gutter.scroll(0, dy)
        else:
            self.gutter.update(0, rect.y(), self.gutter.width(), rect.height())
        if rect.contains(self.viewport().rect()):
            self.resize_gutter()

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self.position_gutter()

    def paint_numbers(self, event):
        painter = QPainter(self.gutter)
        painter.fillRect(event.rect(), QColor("#111b2b" if self.dark else "#e7edf5"))
        block = self.firstVisibleBlock()
        while block.isValid():
            y = self.blockBoundingGeometry(block).translated(self.contentOffset()).top()
            height = self.blockBoundingRect(block).height()
            if y > event.rect().bottom():
                break
            if block.isVisible() and y + height >= event.rect().top():
                current = block == self.textCursor().block()
                painter.setPen(QColor(
                    ("#dce8fa" if current else "#8495aa") if self.dark
                    else ("#21364e" if current else "#65768a")
                ))
                painter.drawText(0, int(y), self.gutter.width() - 10, int(height),
                                 Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter,
                                 str(block.blockNumber() + 1))
            block = block.next()

    def highlight_line(self):
        selection = QTextEdit.ExtraSelection()
        selection.format.setBackground(QColor("#1c2c42" if self.dark else "#edf3ff"))
        selection.format.setProperty(QTextCharFormat.Property.FullWidthSelection, True)
        selection.cursor = self.textCursor()
        selection.cursor.clearSelection()
        self.setExtraSelections([selection])
        self.gutter.update()

    def set_dark(self, dark):
        self.dark = dark
        self.highlighter.set_dark(dark)
        self.highlight_line()

    def go_to_line(self, line):
        block = self.document().findBlockByNumber(line - 1)
        if block.isValid():
            cursor = self.textCursor()
            cursor.setPosition(block.position())
            self.setTextCursor(cursor)
            self.centerCursor()
            self.setFocus()

    def source_text(self):
        # toPlainText() also replaces non-breaking spaces with ASCII spaces.
        return self.document().toRawText().replace("\u2029", "\n")

    def indent_lines(self, remove):
        selection = self.textCursor()
        first = self.document().findBlock(selection.selectionStart())
        end = max(selection.selectionStart(), selection.selectionEnd() - 1)
        last = self.document().findBlock(end)
        cursor = QTextCursor(first)
        cursor.beginEditBlock()
        block = first
        while block.isValid():
            cursor.setPosition(block.position())
            if remove:
                prefix = re.match(r"\t| {1,4}", block.text())
                if prefix:
                    cursor.setPosition(block.position() + prefix.end(), QTextCursor.MoveMode.KeepAnchor)
                    cursor.removeSelectedText()
            else:
                cursor.insertText("    ")
            if block == last:
                break
            block = block.next()
        cursor.endEditBlock()
        if selection.hasSelection():
            selection.setPosition(first.position())
            selection.setPosition(last.position() + last.length() - 1, QTextCursor.MoveMode.KeepAnchor)
        self.setTextCursor(selection)

    def keyPressEvent(self, event):
        if event.key() in (Qt.Key.Key_Return, Qt.Key.Key_Enter):
            cursor = self.textCursor()
            cursor.clearSelection()
            cursor.movePosition(QTextCursor.MoveOperation.StartOfBlock, QTextCursor.MoveMode.KeepAnchor)
            text = cursor.selectedText()
            indent = re.match(r"\s*", text).group()
            if text.rstrip().endswith("{"):
                indent += "    "
            self.insertPlainText("\n" + indent)
        elif event.key() == Qt.Key.Key_Backtab or (
            event.key() == Qt.Key.Key_Tab and event.modifiers() & Qt.KeyboardModifier.ShiftModifier
        ):
            self.indent_lines(True)
        elif event.key() == Qt.Key.Key_Tab and self.textCursor().hasSelection():
            self.indent_lines(False)
        elif event.key() == Qt.Key.Key_Tab:
            count = 4 - self.textCursor().positionInBlock() % 4
            self.insertPlainText(" " * count)
        else:
            super().keyPressEvent(event)
