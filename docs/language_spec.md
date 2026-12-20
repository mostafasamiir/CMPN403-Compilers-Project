# Phase I Language Syntax

This document describes the syntax accepted by the Phase I lexer and parser. It uses the token names in [`tokens.md`](tokens.md). Section-by-section details are in [`declarations_expressions.md`](declarations_expressions.md), [`control_flow_blocks.md`](control_flow_blocks.md) and [`functions_classes.md`](functions_classes.md).

## General rules

- Identifiers start with a letter or `_`; subsequent characters may also include digits.
- Statements end with `;`. Blocks use `{` and `}`.
- A block begins with its declarations, followed by statements; a declaration after a statement in the same block is a syntax error. Nested blocks are allowed. At the top level, declarations and statements may be mixed (global variables).
- Keywords and identifiers are case-sensitive.
- Comments use `//` to end the line or `/* ... */` across lines.
- Types are `int`, `float`, `char`, `string`, and `bool`.

## Construct forms

The examples below show the supported forms; the exact grammar productions are in `src/parser.y`.

```text
int count;
float rate = 1.5;
const int limit = 10;
count = count + 1;

if (count < limit) then { count++; } else { count = 0; }
while (count < limit) { count++; }
repeat { count--; } until (count == 0);
for (int i = 0; i < limit; i++) { count += i; }
switch (count) {
    case 0: break;
    default: count = 1;
}

function int add(int left, int right) {
    return left + right;
}
function reset() { count = 0; }      // no return type: returns nothing
int total = add(2, 3);

class Counter {
    int value;
    Counter(int start) { value = start; }   // constructor (bonus)
    function int get() { return this.value; }
}
Counter item = new Counter();
Counter other = new Counter(5);
item.value = 4;
item.get();
```

## Expression operators

Expressions include numeric literals, boolean/character/string literals, identifiers, parenthesized expressions, function calls, object member access/calls, unary `-` and `!`, arithmetic `* / % + -`, comparisons `== != < <= > >=`, and logical `&& ||`. Assignment operators are `=`, `+=`, `-=`, `*=`, `/=`, and `%=`. The parser precedence declarations are in `src/parser.y`.

## Lexer behavior

The lexer rules, literal forms, escapes, and exact token names are documented in [`tokens.md`](tokens.md). It tracks line numbers and returns `INVALID` after reporting an unknown character, an invalid escape sequence in a string, an unterminated string, an invalid or unterminated character literal, a number too large to store, or an unterminated block comment (reported at the line where the comment starts).

## Error messages

Syntax errors give the line, the unexpected token and, when there are only a few, the tokens that were expected. For a name or literal, the text found is shown too:

```text
line 13: syntax error, unexpected {, expecting then
line 1: syntax error, unexpected identifier, expecting ; (near 'y')
```

After a syntax error at the top level, the parser skips to the next `;` or `}` and carries on, so several errors can be reported in one run. The exit code is 0 for a valid program and 1 for any lexical, syntax or semantic error.
