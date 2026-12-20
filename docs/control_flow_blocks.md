# Statements, Blocks & Control Flow

**Section owner:** Amira El Wakeel (Member 3)
**Grammar:** `src/parser.y`, section *Member 3: Statements / Blocks / Control Flow*
**Tests:** `tests/valid/04_if_else.txt`, `05_loops.txt`, `06_switch.txt`, `07_blocks_scopes.txt`, `tests/invalid/syntax_errors_03_control_flow.txt`, `syntax_errors_08_late_declaration.txt`

This section defines statements, blocks (nested scopes), `if-then-else`, `while`, `repeat-until`, `for`, `switch`, `break` and `continue`. Token names come from [`tokens.md`](tokens.md).

---

## 1. Supported syntax

### Blocks
```text
{
    int x = 1;            // declarations first
    float y;
    x = x + 1;            // then statements
    {
        int z = 2;        // a nested block is a new scope
    }
}
{ }                       // an empty block is allowed
```
- A block is `{ declarations, then statements }`. Either part may be missing.
- A declaration **after** a statement in the same block is a syntax error: `{ x = 1; int y; }`.
- Blocks can be nested to any depth. Each block is a new scope.
- At the top level of the program, declarations and statements may be mixed (global variables).

### if-then-else
```text
if (x > 0) then { y = 1; }
if (x > 0) then { y = 1; } else { y = 2; }
if (x < 0) then { y = -1; } else if (x == 0) then { y = 0; } else { y = 1; }
if (x > 0) then y = 1;               // a body without braces
```
The condition is in `( )` and is followed by the `then` keyword.

### Loops
```text
while (i < 10) { i++; }                       // checks before each loop
repeat { i--; } until (i == 0);               // runs once, then checks; ends with ;
for (int i = 0; i < 10; i++) { sum += i; }    // start; condition; step
for (i = 0; i < 10; i += 2) { sum += i; }
```
- `repeat-until` stops when the condition becomes **true**.
- The `for` start is a declaration or an assignment, and the step is an assignment. All three parts are required.

### switch, break, continue
```text
switch (day) {
    case 1:  hours = 8; break;
    case 2:
    case 3:  hours = 4; break;      // a case may have no statements
    default: hours = 0;
}
while (true) { if (done) then { break; } continue; }
```

---

## 2. Grammar

```yacc
statement        : assignment SEMICOLON | call SEMICOLON | method_call SEMICOLON
                 | block | if_stmt | while_stmt | repeat_stmt | for_stmt
                 | switch_stmt | BREAK SEMICOLON | CONTINUE SEMICOLON
                 | return_stmt ;
statement_list   : statement | statement_list statement ;
declaration_list : var_decl SEMICOLON | declaration_list var_decl SEMICOLON ;
block            : LBRACE RBRACE
                 | LBRACE declaration_list RBRACE
                 | LBRACE statement_list RBRACE
                 | LBRACE declaration_list statement_list RBRACE ;

if_stmt     : IF LPAREN expression RPAREN THEN statement %prec LOWER_THAN_ELSE
            | IF LPAREN expression RPAREN THEN statement ELSE statement ;
while_stmt  : WHILE LPAREN expression RPAREN statement ;
repeat_stmt : REPEAT statement UNTIL LPAREN expression RPAREN SEMICOLON ;
for_stmt    : FOR LPAREN for_start SEMICOLON expression SEMICOLON assignment RPAREN statement ;
for_start   : var_decl | assignment ;
switch_stmt : SWITCH LPAREN expression RPAREN LBRACE case_list RBRACE ;
case_list   : %empty | case_list case_item ;
case_item   : CASE expression COLON | CASE expression COLON statement_list
            | DEFAULT COLON | DEFAULT COLON statement_list ;
```

**Result:** the whole parser builds with **0 shift/reduce and 0 reduce/reduce conflicts**.

### The dangling else
In `if (a) then if (b) then x = 1; else x = 2;` the `else` could belong to either `if`. This is a **shift/reduce conflict**: when the parser sees `else`, it can reduce the inner `if` (giving the else to the outer one) or shift the `else` (giving it to the inner one).

We fix it with two precedence lines at the top of `parser.y`:
```yacc
%nonassoc LOWER_THAN_ELSE
%nonassoc ELSE
```
`ELSE` is listed later, so it has higher precedence than the `if` without an else (`%prec LOWER_THAN_ELSE`). Yacc therefore **shifts** the `else`, and every `else` goes with the **nearest** `if`, as in C and Java. Removing `%prec LOWER_THAN_ELSE` brings back `1 shift/reduce conflict`.

### Why declarations come first without conflicts
`Counter c;` (a declaration with a class type) and `c = 1;` (a statement) both start with an `IDENTIFIER`. If the declaration list could be **empty**, then after `{` the parser would have to decide *before* reading the identifier whether the declarations are over, which is a shift/reduce conflict.

So both lists are **one-or-more**, and `block` lists the four cases (none, only declarations, only statements, both). The parser shifts the `IDENTIFIER` first and decides with the **next** token: another `IDENTIFIER` means a declaration (`Counter c`), and `=`, `(`, `.`, `++` mean a statement.

### Left recursion
`statement_list : statement_list statement` is left-recursive. That's a problem for top-down (LL) parsers, but yacc is a bottom-up LALR parser: it handles left recursion naturally and reduces after every statement, so the stack stays small. Right recursion would also work but would keep every statement on the stack until the end of the list.

---

## 3. How this section connects to the others

| Rule | Used by |
|---|---|
| `statement` | Member 2's `top_item`, and the bodies of `if`, `while`, `repeat`, `for` |
| `block` | Member 4's `function_decl` and `constructor_decl` (function bodies) |
| `declaration_list` | `block` (declarations at the start) |

This section uses Member 2's `var_decl`, `assignment` and `expression`, and Member 4's `call`, `method_call` and `return_stmt`. Global declarations are `top_item : var_decl SEMICOLON` in Member 2's section.

---

## 4. Tests

| File | Expected | What it checks |
|---|---|---|
| `valid/04_if_else.txt` | exit 0 | if-then, if-else, nested if, else-if chain, dangling else, `&& \|\| !` conditions |
| `valid/05_loops.txt` | exit 0 | while, repeat-until, `for` with a declaration and with an assignment, nested loops, `break`, `continue`, bodies without braces |
| `valid/06_switch.txt` | exit 0 | several cases, empty cases, default, an expression as the switch value, empty switch, switch inside a loop |
| `valid/07_blocks_scopes.txt` | exit 0 | declarations at the start of blocks, nested blocks, empty blocks, the same name in an inner scope |
| `invalid/syntax_errors_03_control_flow.txt` | `line 13: syntax error, unexpected {, expecting then`, exit 1 | an `if` without `then` |
| `invalid/syntax_errors_08_late_declaration.txt` | `line 14: syntax error, unexpected int`, exit 1 | a declaration after a statement in a block |

These inputs were also checked and are all rejected: `if x > 0 then`, `if (x) { }` (no `then`), an `else` without an `if`, `while i < 10`, `repeat { } until (x)` without `;`, `repeat { }` without `until`, `for` with commas instead of `;`, `for` with a missing part, `switch x { }`, `case 1 y = 1;` (no `:`), `break` without `;`, and `if (a) then int y = 1;` (a declaration is not a statement).

---

## 5. Phase II notes

Semantic checks that belong to this section:
- `break` outside a loop or switch, and `continue` outside a loop.
- More than one `default` in a switch, and duplicate `case` values.
- Conditions of `if`, `while`, `repeat` and `for` should be boolean.

Quadruples to add (sketch): conditional and unconditional jumps (`JF`, `JMP`) with labels for `if`, the loops and `switch`; `break` jumps to the loop's end label and `continue` to its step/condition label. Each block opens and closes a scope in the symbol table.