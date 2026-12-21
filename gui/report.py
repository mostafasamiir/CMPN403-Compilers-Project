"""Read the compiler's stdout and stderr without altering its CLI."""

from dataclasses import dataclass
import re


SYMBOL_COLUMNS = (
    "ID", "Name", "Kind", "Type", "Scope", "Line",
    "Initialized", "Used", "Owner", "Members", "Signature",
)


@dataclass(frozen=True)
class Diagnostic:
    severity: str
    line: int | None
    message: str


@dataclass
class Report:
    syntax: int
    semantic: int
    quads: list[tuple[str, ...]]
    symbols: list[tuple[str, ...]]
    diagnostics: list[Diagnostic]
    raw: str

    @property
    def warnings(self):
        return sum(item.severity == "Warning" for item in self.diagnostics)


def split_quad(line):
    """Split the four operands, preserving commas and escapes inside literals."""
    if not line.startswith("(") or not line.endswith(")"):
        raise ValueError("Malformed quadruple: " + line)
    fields = []
    start = 1
    quote = None
    escaped = False
    for index in range(1, len(line) - 1):
        char = line[index]
        if quote:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = None
        elif char in ("'", '"'):
            quote = char
        elif char == ",":
            fields.append(line[start:index].strip())
            start = index + 1
    fields.append(line[start:-1].strip())
    if quote or len(fields) != 4:
        raise ValueError("Malformed quadruple: " + line)
    return tuple(fields)


def parse_report(stdout, stderr):
    # Only LF/CRLF delimit records. Unicode whitespace inside quoted
    # source literals (e.g. U+0085) is part of the operand.
    lines = stdout.replace("\r\n", "\n").split("\n")
    if len(lines) < 5:
        raise ValueError("Compiler did not produce a complete report.")
    syntax = re.fullmatch(r"Syntax errors: (\d+)", lines[0])
    semantic = re.fullmatch(r"Semantic errors: (\d+)", lines[1])
    if not syntax or not semantic or lines[2] not in ("Quadruples", "Quadruples (incomplete)"):
        raise ValueError("Unrecognized compiler report.")
    try:
        boundary = lines.index("Symbol table", 3)
    except ValueError:
        raise ValueError("Compiler report has no symbol table.") from None
    if boundary + 1 >= len(lines) or tuple(lines[boundary + 1].split()) != SYMBOL_COLUMNS:
        raise ValueError("Unrecognized symbol table header.")
    quads = [split_quad(line) for line in lines[3:boundary]]
    symbols = [tuple(line.split(maxsplit=10)) for line in lines[boundary + 2:] if line]
    numeric_columns = (0, 4, 5, 6, 7, 8, 9)
    if any(len(row) != len(SYMBOL_COLUMNS) or
           any(not re.fullmatch(r"[0-9]+", row[column]) for column in numeric_columns)
           for row in symbols):
        raise ValueError("Malformed symbol table row.")

    diagnostics = []
    for line in stderr.replace("\r\n", "\n").split("\n"):
        match = re.fullmatch(r"line (\d+): (.*)", line)
        if not match:
            if line:
                diagnostics.append(Diagnostic("Compiler", None, line))
            continue
        number, message = match.groups()
        severity = "Syntax"
        for prefix, category in (("semantic error: ", "Semantic"), ("warning: ", "Warning")):
            if message.startswith(prefix):
                severity = category
                message = message[len(prefix):]
                break
        diagnostics.append(Diagnostic(severity, int(number), message))
    raw = stderr.rstrip() + ("\n\n" if stderr.strip() else "") + stdout
    return Report(int(syntax[1]), int(semantic[1]), quads, symbols, diagnostics, raw)
