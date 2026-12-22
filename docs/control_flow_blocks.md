# Statements, Blocks & Control Flow

**Section owner:** Amira El Wakeel (Member 3)
**Grammar:** `src/parser.y`, section *Member 3: Statements / Blocks / Control Flow*
**Phase II code:** `src/control.c`, `src/control.h`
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
- The `for` start is a declaration or an assignment, and the step is an assignment. All three parts are required. Reads of unset values, attribute reads and call requirements in the step are deferred until the body has been emitted. The compiler then checks the paths that reach each read in the actual update, including paths through `continue`. A skipped or unreachable update creates no initialization requirement.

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
block            : block_open RBRACE
                 | block_open declaration_list RBRACE
                 | block_open statement_list RBRACE
                 | block_open declaration_list statement_list RBRACE ;
block_open       : LBRACE ;

if_stmt     : if_head statement %prec LOWER_THAN_ELSE
            | if_head statement ELSE statement ;
if_head     : IF LPAREN expression RPAREN THEN ;
while_stmt  : WHILE LPAREN expression RPAREN statement ;
repeat_stmt : REPEAT statement UNTIL LPAREN expression RPAREN SEMICOLON ;
for_stmt    : FOR LPAREN for_start SEMICOLON expression SEMICOLON assignment RPAREN statement ;
for_start   : var_decl | assignment ;
switch_stmt : SWITCH LPAREN expression RPAREN LBRACE case_list RBRACE ;
case_list   : %empty | case_list case_item ;
case_item   : case_label | case_label statement_list ;
case_label  : CASE expression COLON | DEFAULT COLON ;
```

The actions are left out here. Phase II added three small helper rules so that an action can run at the right moment: `block_open` opens the scope as soon as `{` is read, `if_head` emits the jump after the condition and before the then-part, and `case_label` holds the action of a `case` or `default` label once instead of twice. Writing the same action in two alternatives that start the same way would give Bison a conflict. The other rules put their actions in the middle of the rule (section 5).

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

## 5. Phase II: scopes, jumps and checks

**Code:** `src/control.c` and `src/control.h`. The grammar actions in this section of `parser.y` only call these functions, one per position in a rule. The functions emit the quadruples and do the checks.
**Golden tests:** `tests/phase2/golden/scopes`, `control_flow`, `switch`, `control_errors`, `block_recovery`, `conditional_init`, `combined` (`.txt` input, `.expected` output).

### 5.1 How it works

Every block, `if`, loop and `switch` that is still open sits on a **stack**, with the innermost one on top. Each entry holds that construct's labels. The parts of a construct (its condition, body and end) find their labels on the stack, and `break` / `continue` search down the stack for the nearest loop or switch.

### 5.2 Scopes

- `{` opens a new scope and `}` closes it (`open_block` / `close_block`). A `for` loop also opens a scope for a variable declared in its start part.
- A name declared in an inner block **hides** the outer one only inside that block. Quadruples write the inner one as `name#ID`, its symbol ID.
- Two sibling blocks have separate scopes, so both can declare `y`.
- After `}`, the outer name is visible again. Closed scopes stay in the printed symbol table.
- A variable or object is definitely initialized at a join if every path reaching it writes the binding or it was already initialized. The compiler follows both outcomes of an unknown test and only the possible outcome of a known test. Each `if` arm starts with the same incoming state. An arm that returns does not reach the next statement (`conditional_init.txt`, `definite_init.txt`).
- An unknown `while` or `for` test allows zero iterations. A `repeat` runs its body at least once. The compiler checks `continue` paths before the `until` test and `break` paths at the loop exit. Switch bodies account for direct entry and fall-through. A missing default leaves a possible unmatched path unless the cases cover the selector.
- A `for` update cannot initialize the first iteration's body. If the update reads an unset variable, the compiler checks every path reaching the update, including `continue`. A path ending in `break` or `return` skips the update.
- A `switch` requires a value, even with only a `default`. When a case expression invokes code, a variable selector is copied to a temporary before the call so later case tests continue to use the original selector value. For a Boolean selector, `case true` and `case false` cover both values in either order. A reachable `break` can still lead to a missing return.

From `scopes.txt`:

```text
int x = 1;
{
    float x = 2.5;          // hides the outer x inside this block only
    x = x + 1.0;
    { int y = 3; y++; }     // two sibling blocks: each y is separate
    { int y = 4; y++; }
}
x = x + 1;                  // the outer int x again
```

```text
(=, 1, -, x)
(=, 2.5, -, x#2)
(+, x#2, 1.0, $t1)
(=, $t1, -, x#2)
(=, 3, -, y)
(+, y, 1, y)
(=, 4, -, y#4)
(+, y#4, 1, y#4)
(+, x, 1, $t2)
(=, $t2, -, x)
...
ID Name Kind Type Scope Line ...
1 x variable int 0 2 ...
2 x variable float 1 4 ...
3 y variable int 2 6 ...
4 y variable int 3 7 ...
```

**For Member 4 (function bodies):** a function's parameters and its body share one scope, so a local with the same name as a parameter is a duplicate. Enter the parameter scope, call `use_scope_for_body()` just before the body's `{`, and leave the scope after the body. The next `{` then reuses the parameter scope instead of opening a new one.

### 5.3 Quadruples

| Quadruple | Description |
|---|---|
| `(LABEL, -, -, L)` | Marks a place that jumps can go to |
| `(JMP, -, -, L)` | Always jump to label `L` |
| `(JF, c, -, L)` | Jump to label `L` if `c` is false |
| `(==, x, v, t)` | `switch`: `t = (x == v)`, one per `case` (Member 2's `binary_expr`) |

Layout of each construct (`cond` is the condition's own quadruples, `c` its result):

| Construct | Quadruples |
|---|---|
| `if (c) then S` | `cond` `(JF, c, -, L1)` `S` `(LABEL, -, -, L1)` |
| `if (c) then S1 else S2` | `cond` `(JF, c, -, L1)` `S1` `(JMP, -, -, L2)` `(LABEL, -, -, L1)` `S2` `(LABEL, -, -, L2)` |
| `while (c) S` | `(LABEL, -, -, L1)` `cond` `(JF, c, -, L2)` `S` `(JMP, -, -, L1)` `(LABEL, -, -, L2)` |
| `repeat S until (c);` | `(LABEL, -, -, L1)` `S` `(LABEL, -, -, L2)` `cond` `(JF, c, -, L1)` `(LABEL, -, -, L3)` |
| `for (I; c; U) S` | `I` `(LABEL, -, -, L1)` `cond` `(JF, c, -, L4)` `(JMP, -, -, L3)` `(LABEL, -, -, L2)` `U` `(JMP, -, -, L1)` `(LABEL, -, -, L3)` `S` `(JMP, -, -, L2)` `(LABEL, -, -, L4)` |
| `switch` | For each `case v:` `(==, x, v, t)` `(JF, t, -, Lnext)` `(LABEL, -, -, Lbody)` and its statements. `default:` has a body label but no test. |

| Statement | Jumps to |
|---|---|
| `break` | The end label of the nearest loop or `switch` |
| `continue` in `while` | The top of the loop (the condition) |
| `continue` in `repeat-until` | The condition check (`L2` above) |
| `continue` in `for` | The update part `U` (`L2` above) |

Notes:
- **`repeat-until`** stops when the condition is **true**, so `(JF, c, -, L1)` jumps back to the top while it is false.
- **`for`:** the update `U` is written before the body in the source, so the code jumps over it the first time (`JMP L3`). After each pass, the body jumps back to `U`, and `U` jumps to the condition.
- **`switch`:** a case whose body does not end with `break` **falls through** into the next body, skipping that case's test. The jump from one body to the next does this.

From `control_flow.txt`, the `while` loop with `continue` and `break`:

```text
while (n < 10) {
    n++;
    if (n == 3) then { continue; }
    if (n == 7) then { break; }
    sum += n;
}
```

```text
(LABEL, -, -, $L4)
(<, n, 10, $t3)
(JF, $t3, -, $L5)
(+, n, 1, n)
(==, n, 3, $t4)
(JF, $t4, -, $L6)
(JMP, -, -, $L4)          continue: back to the condition
(LABEL, -, -, $L6)
(==, n, 7, $t5)
(JF, $t5, -, $L7)
(JMP, -, -, $L5)          break: out of the loop
(LABEL, -, -, $L7)
(+, sum, n, sum)
(JMP, -, -, $L4)
(LABEL, -, -, $L5)
```

From `switch.txt` (case 2 has no statements and falls through into case 3, and case 3 falls through into default):

```text
switch (day) {
    case 1: hours = 8; break;
    case 2:
    case 3: hours = 4;
    default: hours += 1;
}
```

```text
(==, day, 1, $t1)
(JF, $t1, -, $L3)
(LABEL, -, -, $L2)
(=, 8, -, hours)
(JMP, -, -, $L1)          break
(JMP, -, -, $L4)          fall through (never reached after break)
(LABEL, -, -, $L3)
(==, day, 2, $t2)
(JF, $t2, -, $L5)
(LABEL, -, -, $L4)
(JMP, -, -, $L6)          fall through from case 2 into case 3
(LABEL, -, -, $L5)
(==, day, 3, $t3)
(JF, $t3, -, $L7)
(LABEL, -, -, $L6)
(=, 4, -, hours)
(JMP, -, -, $L8)          fall through into default
(LABEL, -, -, $L7)
(LABEL, -, -, $L8)        default: no test
(+, hours, 1, hours)
(LABEL, -, -, $L1)        end of the switch
```

### 5.4 Semantic checks

| Check | Example | Message |
|---|---|---|
| Condition is not `bool` | `if (x) then { }` with `int x` | `condition of 'if' must be bool, got int` (also `while`, `repeat-until`, `for`) |
| `break` outside a loop or switch (bonus) | `break;` at the top level | `'break' is not inside a loop or switch` |
| `continue` outside a loop (bonus) | `continue;` in a `switch` that is not in a loop | `'continue' is not inside a loop` |
| The same `case` value twice (bonus) | `case 1: ... case 1:` | `duplicate case value 1` |
| Two `default` labels (bonus) | `default: default:` | `more than one 'default' in a switch` |
| A `case` after `default` (bonus) | `default: ... case 2:` | `'case' after 'default' can never be reached; put 'default' last` |
| A `case` value of the wrong type | `case "s":` in a `switch` on an `int` | `operator '==' cannot be applied to int and string` (Member 2's check) |

A condition that already failed a check is not reported again.

### 5.5 Syntax error recovery in blocks

The parser recovers at the top level (Member 1). After a syntax error inside a nested block, it skips to the `}` of the outermost block. `reset_control()` then closes every scope and every `if`, loop and `switch` that was left open. This means the following statements are global again, and lookup finds the outer names. From `block_recovery.txt` (the line numbers are the file's, which starts with two comment lines):

```text
int x = 1;
{ int a = 1; { a = ; } }       // error on line 4
x = 2;                          // the global x
int z = ;                       // error on line 6: reported with its own line
int after = 3;                  // declared in the global scope (0)
```

```text
line 4: syntax error, unexpected ;
line 6: syntax error, unexpected ;
...
1 x variable int 0 3 ...
2 a variable int 1 4 ...
3 after variable int 0 7 ...
```

### 5.6 Combined example

`combined.txt` puts every section together: Mostafa's declarations (a constant, a `float` that receives `int` values), Ali's class, object and method calls, and this section's nested control flow and shadowing. It compiles with no errors or warnings.

```text
const int LIMIT = 3;
float total = 0;

class Account {
    int balance = 0;
    function int deposit(int amount) {
        if (amount > 0) then { balance = balance + amount; }
        return balance;
    }
}

Account acc = new Account();
int day = 0;
while (day < LIMIT) {
    int day2 = day * 2;
    for (int i = 0; i < 4; i++) {
        if (i == 1) then { continue; }
        switch (i) {
            case 0: total = total + acc.deposit(day2); break;
            case 3: total = total + 0.5;
            default: total = total + 1;
        }
    }
    {
        float total = 1.5;          // hides the outer total inside this block only
        total = total * 2.0;
    }
    if (acc.deposit(0) > 10) then { break; }
    day++;
}
total = total / 2;
```

**The targets of the nested jumps.** Three loops or switches are open at the same time, and each jump goes to the nearest one of the right kind (line numbers are the file's, which starts with two comment lines):

| Statement | Nearest target | Quadruple |
|---|---|---|
| `continue` (line 19) | the `for` loop: its step `i++` | `(JMP, -, -, $L5)` |
| `break` in `case 0` (line 21) | the `switch`, not the loops | `(JMP, -, -, $L9)` |
| `break` (line 30) | the `while` loop (the `for` has already closed) | `(JMP, -, -, $L3)` |

```text
(LABEL, -, -, $L2)          while: condition
(<, day, LIMIT, $t5)
(JF, $t5, -, $L3)
...
(LABEL, -, -, $L4)          for: condition
(<, i, 4, $t7)
(JF, $t7, -, $L7)
(JMP, -, -, $L6)
(LABEL, -, -, $L5)          for: step   <- continue
(+, i, 1, i)
(JMP, -, -, $L4)
(LABEL, -, -, $L6)          for: body
(==, i, 1, $t8)
(JF, $t8, -, $L8)
(JMP, -, -, $L5)            continue
(LABEL, -, -, $L8)
(==, i, 0, $t9)             switch: case 0
(JF, $t9, -, $L11)
(LABEL, -, -, $L10)
(PARAM, acc, -, -)
(PARAM, day2, -, -)
(CALL, Account.deposit, 2, $t10)
(INTTOFLOAT, $t10, -, $t11)
(+, total, $t11, $t12)
(=, $t12, -, total)
(JMP, -, -, $L9)            break: end of the switch
...
(LABEL, -, -, $L9)          switch: end
(JMP, -, -, $L5)            for: back to the step
(LABEL, -, -, $L7)          for: end
...
(JF, $t19, -, $L15)
(JMP, -, -, $L3)            break: end of the while
(LABEL, -, -, $L15)
(+, day, 1, day)
(JMP, -, -, $L2)
(LABEL, -, -, $L3)          while: end
```

**The shadowed name.** Inside the inner block, `total` is the new `float total` (symbol 11, scope 8), written as `total#11`. Before and after that block, `total` is the global one (symbol 2, scope 0), written as plain `total`:

```text
(=, 1.5, -, total#11)
(*, total#11, 2.0, $t17)
(=, $t17, -, total#11)
...
(/, total, $t20, $t21)
(=, $t21, -, total)
...
2 total variable float 0 4 1 1 0 0 -
11 total variable float 8 27 1 1 0 0 -
```
