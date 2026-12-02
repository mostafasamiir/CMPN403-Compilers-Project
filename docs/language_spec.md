# Phase I Language Syntax Proposal

This document records the syntax the Phase I lexer/parser are intended to accept. It uses the token names in [`tokens.md`](tokens.md). The token names and syntax should be agreed by the team before grammar sections are finalized.

## General rules

- Identifiers start with a letter or `_`; subsequent characters may also include digits.
- Statements end with `;`. Blocks use `{` and `}`.
- A block begins with its declarations, followed by statements; a declaration after a statement in the same block is a syntax error. Nested blocks are allowed. At the top level, declarations and statements may be mixed (global variables).
- Keywords and identifiers are case-sensitive.
- Comments use `//` to end the line or `/* ... */` across lines.
- Types are `int`, `float`, `char`, `string`, and `bool`.

## Construct forms

The examples below illustrate the intended forms; exact grammar productions are implemented in the member-owned sections of `src/parser.y`.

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

The lexer rules, literal forms, escapes, and exact token names are documented in [`tokens.md`](tokens.md). It tracks line numbers and returns `INVALID` after reporting an unknown character or unterminated block comment.
