# CMPN403 Project Report: Phase II

Cairo University, Faculty of Engineering. Languages and Compilers (CMP(N)403).

| Member | Section |
|---|---|
| Adam Amr | Lexer, shared storage, diagnostics and compiler output |
| Mostafa Samir | Declarations, types and expressions; assembles this report |
| Amira El Wakeel | Blocks, scopes and control flow |
| Ali Osama | Functions, classes and objects |

---

## 1. Project overview

We designed a small statically typed, C-like language with classes, and built a compiler for it with Flex and Bison. The compiler reads one source file and prints the four outputs the brief asks for:

1. **Syntax errors**, with line numbers. The parser can resume at a top-level boundary and report several errors in one run.
2. **Semantic errors**, such as undeclared names, type mismatches and writes to constants.
3. **Quadruples** `(op, arg1, arg2, result)`, the intermediate code for the program.
4. **The symbol table**, listing registered symbols with their kind, type, scope and usage.

The grammar accepts the following constructs.
- **Types:** `int`, `float`, `char`, `string`, `bool` and class types.
- **Declarations:** variables and constants.
- **Expressions:** arithmetic, comparison and logical.
- **Assignments:** simple and compound, plus `++`/`--`.
- **Control flow:** `if-then-else`, `while`, `repeat-until`, `for` and `switch`, with nested block scopes.
- **Functions and classes:** functions, and classes with attributes, methods and constructors.

The full syntax is in [`language_spec.md`](language_spec.md).

**Current implementation.** The compiler checks declarations, assignments and expressions and generates quadruples for them. It opens and closes a scope for every block and generates labels and jumps for `if-then-else`, `while`, `repeat-until`, `for`, `switch`, `break` and `continue`. Functions, classes and objects are registered and checked, and calls, returns, object creation and attribute access generate quadruples.

### Example

Source:

```text
int a = 2, b = 3;
float avg = (a + b) / 2.0;
bool big = avg > 2 && !(a == b);
const int LIMIT = 10;
LIMIT = a * b;
```

Output (diagnostics first, then the report):

```text
line 5: semantic error: cannot assign to constant 'LIMIT'
line 3: warning: variable 'big' is declared but never used
line 4: warning: constant 'LIMIT' is declared but never used
Syntax errors: 0
Semantic errors: 1
Quadruples (incomplete)
(=, 2, -, a)
(=, 3, -, b)
(+, a, b, $t1)
(INTTOFLOAT, $t1, -, $t2)
(/, $t2, 2.0, $t3)
(=, $t3, -, avg)
(INTTOFLOAT, 2, -, $t4)
(>, avg, $t4, $t5)
(==, a, b, $t6)
(NOT, $t6, -, $t7)
(&&, $t5, $t7, $t8)
(=, $t8, -, big)
(=, 10, -, LIMIT)
Symbol table
ID Name Kind Type Scope Line Initialized Used Owner Members Signature
1 a variable int 0 1 1 1 0 0 -
2 b variable int 0 1 1 1 0 0 -
3 avg variable float 0 2 1 1 0 0 -
4 big variable bool 0 3 1 0 0 0 -
5 LIMIT constant int 0 4 1 0 0 0 -
```

The `int` values meeting a `float` on lines 2 and 3 are converted first (`INTTOFLOAT`). The rejected assignment on line 5 produces no quadruples, and the header says `(incomplete)` because the program has an error.

---

## 2. Tools and technologies

| Tool | Windows | Linux | Purpose |
|---|---|---|---|
| Flex | 2.6.4 (`win_flex`) | 2.6.4 | Generates the lexer from `src/lexer.l` |
| GNU Bison | 3.8.2 (`win_bison`) | 3.8.2 | Generates the LALR(1) parser from `src/parser.y` |
| GCC | 16.2.0 (MinGW-w64) | 13.3.0 | Compiles the generated C with the C modules, as `-std=gnu11 -Wall -Wextra` |
| GNU Make | | 4.3 | Builds and runs the tests on Linux (`make`, `make test`) |
| `build.bat` / `run_tests.bat` | | | Build and test on Windows |
| C (GNU C11) | | | Semantic modules: symbol table, quadruples, types, checks |
| Git and GitHub | | | Version control and pull requests |

The Linux versions are from Ubuntu 24.04 (under WSL), where a clean build passes the full `make test` suite with no compiler warnings; the Windows build passes `run_tests.bat` the same way.

### Source files

| File | Owner | Role |
|---|---|---|
| `src/lexer.l` | Adam | Tokens, literals, comments, lexical errors |
| `src/parser.y` | all four, one section each | Grammar, semantic actions, error recovery, `main` |
| `src/compiler.c`, `compiler.h` | Adam | Symbol table, scopes, quadruple list, diagnostics, report |
| `src/types.c`, `types.h` | Mostafa | Types and the shared type-compatibility rules |
| `src/semantics.c`, `semantics.h` | Mostafa | Declarations, variable checks, expressions, assignments |
| `src/control.c`, `control.h` | Amira | Block scopes, labels and jumps for control flow, control-flow checks |
| `src/classes.c`, `classes.h` | Ali | Functions, methods, constructors, classes, objects: registration, call and member-access checks, FUNC/CALL/RETURN/NEW/GETFIELD/SETFIELD quadruples |

---

## 3. Building and running

```text
# Linux
make
./compiler program.txt
./compiler < program.txt

# Windows PowerShell
.\build.bat
.\compiler.exe program.txt
Get-Content -Raw program.txt | .\compiler.exe
```

Diagnostics go to standard error and the report to standard output. The exit code is **0** for a program with no errors, **1** if there is any lexical, syntax or semantic error, and **2** if the file can't be opened or the command line is wrong. Warnings don't change the exit code.

---

## 4. Tokens

The lexer returns 62 distinct named tokens, including `INVALID`. The keywords `true` and `false` share one token, `BOOLEAN_LITERAL`. See [`tokens.md`](tokens.md) for the associated values.

### Keywords

| Source text | Token | Description |
|---|---|---|
| `int` | `INT` | Integer type |
| `float` | `FLOAT_TYPE` | Floating-point type |
| `char` | `CHAR_TYPE` | Character type |
| `string` | `STRING_TYPE` | String type |
| `bool` | `BOOL_TYPE` | Boolean type |
| `const` | `CONST` | Constant declaration |
| `if`, `then`, `else` | `IF`, `THEN`, `ELSE` | Conditional statement |
| `while` | `WHILE` | Pre-test loop |
| `repeat`, `until` | `REPEAT`, `UNTIL` | Post-test loop |
| `for` | `FOR` | Counted loop |
| `switch`, `case`, `default` | `SWITCH`, `CASE`, `DEFAULT` | Multiway selection |
| `break`, `continue`, `return` | `BREAK`, `CONTINUE`, `RETURN` | Control transfer |
| `function` | `FUNCTION` | Function or method declaration |
| `class` | `CLASS` | Class declaration |
| `new` | `NEW` | Object creation |
| `this` | `THIS` | The current object |
| `true`, `false` | `BOOLEAN_LITERAL` | Boolean literal |

### Names and literals

| Source form | Token | Description |
|---|---|---|
| A letter or `_`, then letters, digits or `_` | `IDENTIFIER` | Name of a variable, constant, function, class, attribute or method |
| `42` | `INTEGER_LITERAL` | Whole decimal number |
| `3.5`, `.25`, `2e4` | `FLOAT_LITERAL` | Decimal or exponent number |
| `'x'`, `'\n'` | `CHARACTER_LITERAL` | One character in single quotes |
| `"hello"`, `"a\tb"` | `STRING_LITERAL` | Text in double quotes |

Escapes `\\ \" \' \n \r \t \0 \xHH` are accepted in character and string literals.

### Operators

| Source text | Token | Description |
|---|---|---|
| `+` `-` `*` `/` `%` | `PLUS` `MINUS` `MULTIPLY` `DIVIDE` `MODULO` | Arithmetic; `-` is also unary minus |
| `==` `!=` | `EQUAL` `NOT_EQUAL` | Equality |
| `<` `<=` `>` `>=` | `LESS` `LESS_EQUAL` `GREATER` `GREATER_EQUAL` | Comparison |
| `&&` `\|\|` `!` | `AND` `OR` `NOT` | Logical and, or, not |
| `=` | `ASSIGN` | Assignment |
| `+=` `-=` `*=` `/=` `%=` | `PLUS_ASSIGN` `MINUS_ASSIGN` `MULTIPLY_ASSIGN` `DIVIDE_ASSIGN` `MODULO_ASSIGN` | Compound assignment |
| `++` `--` | `INCREMENT` `DECREMENT` | Add or subtract one |
| `.` | `DOT` | Attribute or method access |

### Delimiters and the error token

| Source text | Token | Description |
|---|---|---|
| `(` `)` | `LPAREN` `RPAREN` | Grouping, conditions, parameters and arguments |
| `{` `}` | `LBRACE` `RBRACE` | Blocks and class bodies |
| `[` `]` | `LBRACKET` `RBRACKET` | Reserved: recognized but not used by the grammar |
| `;` | `SEMICOLON` | Ends a declaration or statement |
| `,` | `COMMA` | Separates declarators, parameters and arguments |
| `:` | `COLON` | Ends a `case` or `default` label |
| (bad input) | `INVALID` | Returned after the lexer reports an invalid character, a bad or unterminated literal, a number too large to store, or an unterminated comment |

Whitespace and comments (`// ...` and `/* ... */`) are skipped.

---

## 5. Symbol table

Each successful insertion creates a row. A duplicate declaration in the same scope leaves the original row intact. The symbol table retains rows after a scope closes. The table below describes the storage format, including fields reserved for functions and classes.

| Column | Meaning |
|---|---|
| ID | Unique symbol number, in declaration order |
| Name | The name as written |
| Kind | `variable`, `constant`, `parameter`, `function`, `class`, `attribute`, `method`, `object` or `constructor` |
| Type | A built-in type, a class name, `<error>` for an unknown type, or `-` when no type was supplied |
| Scope | ID of the scope it was declared in; `0` is the global scope |
| Line | Source line of the declaration |
| Initialized | `1` for parameters, registered functions and classes, and values after a successful initializer or assignment. A failed write leaves the flag unchanged. |
| Used | `1` after a variable read attempt, including an uninitialized read, compound assignment or update |
| Owner | For an attribute, method or constructor: the ID of its class, else `0` |
| Members | For a class, the member scope ID. For a function, method or constructor, the parameter scope ID. Otherwise `0`. |
| Signature | For a function, method or constructor: its parameter types, else `-` |

Lookup starts in the innermost active scope and moves outward. The [infrastructure test](../tests/phase2/infrastructure.c) exercises this behavior directly.

In [`unread.txt`](../tests/phase2/golden/unread.txt), two writes to `total` leave `Used` at 0 and trigger an unused-variable warning. The increment `steps++` reads the previous value, so `steps` has both flags set.

```text
ID Name Kind Type Scope Line Initialized Used Owner Members Signature
1 total variable int 0 2 1 0 0 0 -
3 steps variable int 0 7 1 1 0 0 -
```

A class, its attribute, constructor and method (source in [`functions_classes.md`](functions_classes.md)). *Owner* is the class's ID, and *Members* is the ID of the scope holding the members. For a function, method or constructor, *Members* is its parameter scope and *Signature* lists the parameter types:

```text
ID Name Kind Type Scope Line Initialized Used Owner Members Signature
1 Counter class - 0 1 1 0 0 1 -
2 value attribute int 1 2 1 1 1 0 -
3 new constructor - 1 3 1 0 1 2 (int)
4 start parameter int 2 3 1 1 0 0 -
5 get method int 1 4 1 0 1 3 ()
```

A constructor is stored under the keyword `new`, so the class name stays usable as a type inside the class.

---

## 6. Quadruples

Each quadruple is `(op, arg1, arg2, result)`.
- **Empty operand:** written `-`.
- **Temporaries and labels:** `$t1, $t2, ...` and `$L1, $L2, ...`. The `$` keeps them apart from user names.
- **Literal operands** preserve quoted text. The compiler formats numbers by value, so `007` becomes `7`, `.25` becomes `0.25` and `2e4` becomes `20000.0`.
- **Shadowed names:** a name declared again in an inner scope is written `name#ID` (its symbol ID), so the two stay distinct.

### Declarations, assignments and expressions

| Quadruple | Description |
|---|---|
| `(=, a, -, x)` | `x = a`. Used for initializers and assignments |
| `(+, a, b, t)` | `t = a + b` |
| `(-, a, b, t)` | `t = a - b` |
| `(*, a, b, t)` | `t = a * b` |
| `(/, a, b, t)` | `t = a / b`; an `int` result when both are `int`, else `float` |
| `(%, a, b, t)` | `t = a mod b`; both must be `int` |
| `(<, a, b, t)` | `t = (a < b)`, a `bool` |
| `(<=, a, b, t)` | `t = (a <= b)` |
| `(>, a, b, t)` | `t = (a > b)` |
| `(>=, a, b, t)` | `t = (a >= b)` |
| `(==, a, b, t)` | `t = (a == b)` |
| `(!=, a, b, t)` | `t = (a != b)` |
| `(&&, a, b, t)` | `t = a and b`; both sides are evaluated (no short-circuit) |
| `(\|\|, a, b, t)` | `t = a or b`; both sides are evaluated |
| `(NEG, a, -, t)` | `t = -a` |
| `(NOT, a, -, t)` | `t = not a` |
| `(INTTOFLOAT, a, -, t)` | `t = a` converted from `int` to `float` (bonus) |

Statements reuse these operations:

| Source | Quadruples |
|---|---|
| `int x = e;` or `x = e;` | code for `e`, then `(=, e, -, x)` |
| `x += e;` (also `-=` `*=` `/=` `%=`) | `(+, x, e, x)` |
| `x++;` / `x--;` | `(+, x, 1, x)` / `(-, x, 1, x)`; `1.0` when `x` is a `float` |

**Type conversion (bonus).** When an `int` meets a `float`, it is converted with `INTTOFLOAT` before it's used. This happens in arithmetic and comparisons, and when an `int` is stored in a `float`. Literals are converted too, as in the lectures' unoptimized intermediate code (`t1 = inttofloat(60)`). For `float sum = f + i;`:

```text
(INTTOFLOAT, i, -, $t3)
(+, f, $t3, $t4)
(=, $t4, -, sum)
```

The destination type affects the store. Each operator uses its own operands to determine when conversion occurs. With `int i = 5;`, the two divisions below produce different values.

| Source | Order of operations | Stored value |
|---|---|---|
| `float f = i / 2;` | Divide two integers, then widen the quotient | `2.0` |
| `float f = i / 2.0;` | Widen `i`, then divide two floats | `2.5` |

Operators are emitted when the parser reduces them, so the order follows precedence and associativity. For `x = a + b * c;`:

```text
(*, b, c, $t1)
(+, a, $t1, $t2)
(=, $t2, -, x)
```

When an initializer or assignment fails a semantic check, the compiler discards its right-hand side calculations and leaves the destination's initialization flag unchanged. Earlier valid declarators in the same statement keep their instructions. The report marks the quadruples as incomplete.

### Control flow

| Quadruple | Description |
|---|---|
| `(LABEL, -, -, L)` | Marks a place that jumps can go to |
| `(JMP, -, -, L)` | Always jump to label `L` |
| `(JF, c, -, L)` | Jump to label `L` if `c` is false |
| `(==, x, v, t)` | `switch`: `t = (x == v)`, one per `case` |

| Construct | Layout (`cond` computes `c`) |
|---|---|
| `if (c) then S` | `cond` `(JF, c, -, L1)` `S` `(LABEL, -, -, L1)` |
| `if (c) then S1 else S2` | `cond` `(JF, c, -, L1)` `S1` `(JMP, -, -, L2)` `(LABEL, -, -, L1)` `S2` `(LABEL, -, -, L2)` |
| `while (c) S` | `(LABEL, -, -, L1)` `cond` `(JF, c, -, L2)` `S` `(JMP, -, -, L1)` `(LABEL, -, -, L2)` |
| `repeat S until (c);` | `(LABEL, -, -, L1)` `S` `(LABEL, -, -, L2)` `cond` `(JF, c, -, L1)` `(LABEL, -, -, L3)` |
| `for (I; c; U) S` | `I` `(LABEL, -, -, L1)` `cond` `(JF, c, -, L4)` `(JMP, -, -, L3)` `(LABEL, -, -, L2)` `U` `(JMP, -, -, L1)` `(LABEL, -, -, L3)` `S` `(JMP, -, -, L2)` `(LABEL, -, -, L4)` |
| `switch (x)` | Per `case v:` `(==, x, v, t)` `(JF, t, -, Lnext)` `(LABEL, -, -, Lbody)`. A body without `break` falls through to the next body. `default:` has no test. |

`break` jumps to the end of the nearest loop or `switch`. `continue` jumps to the condition of a `while`, the condition check of a `repeat-until` (`L2`), or the update of a `for` (`L2`).

For `if (x > 0) then { y = 1; } else { y = 2; }`:

```text
(>, x, 0, $t1)
(JF, $t1, -, $L1)
(=, 1, -, y)
(JMP, -, -, $L2)
(LABEL, -, -, $L1)
(=, 2, -, y)
(LABEL, -, -, $L2)
```

For `for (int i = 0; i < 3; i++) { s += i; }`:

```text
(=, 0, -, i)
(LABEL, -, -, $L1)
(<, i, 3, $t1)
(JF, $t1, -, $L4)
(JMP, -, -, $L3)
(LABEL, -, -, $L2)
(+, i, 1, i)
(JMP, -, -, $L1)
(LABEL, -, -, $L3)
(+, s, i, s)
(JMP, -, -, $L2)
(LABEL, -, -, $L4)
```

More examples, including `while` with `break`/`continue` and `switch` fall-through, are in [`control_flow_blocks.md`](control_flow_blocks.md).

### Functions, classes and objects

| Quadruple | Description |
|---|---|
| `(FUNC, f, -, -)` | Start of function, method or constructor `f` (`Counter.get`, `Counter.new`) |
| `(FORMAL, p, -, -)` | Parameter `p`, in order, after `FUNC` |
| `(ENDFUNC, f, -, -)` | End of the body |
| `(RETURN, v, -, -)` | `return v;`, `v` converted to the return type |
| `(RETURN, -, -, -)` | `return;` |
| `(PARAM, v, -, -)` | Pass argument `v`. A method call passes the object first |
| `(CALL, f, n, t)` | Call `f` with the last `n` parameters; `t` receives the result (`-` for none) |
| `(NEW, C, -, t)` | `t` is a new object of class `C` |
| `(GETFIELD, obj, C.a, t)` | `t = obj.a` |
| `(SETFIELD, obj, C.a, v)` | `obj.a = v` |
| `(CLASS, C, -, -)`, `(ENDCLASS, C, -, -)` | Start and end of a class body |

Examples from the compiler (`int g = c.get();` with `c.value = 7;` before it): `(SETFIELD, c, Counter.value, 7)`, `(PARAM, c, -, -)`, `(CALL, Counter.get, 1, $t3)`, `(=, $t3, -, g)`. See [`functions_classes.md`](functions_classes.md) for the full rules and a worked example.

---

## 7. Semantic checks

### Declarations, types and expressions

| Check | Example | Message |
|---|---|---|
| Declared twice in the same scope | `int a; int a;` | `'a' is already declared in this scope` |
| Unknown class used as a type | `Missing obj;` | `unknown type 'Missing'` |
| Initializer of the wrong type | `int n = "hi";` | `type mismatch in initializer of 'n': expected int, got string` |
| Assignment of the wrong type | `int n; n = 1.5;` | `type mismatch in assignment to 'n': expected int, got float` |
| Operator on the wrong types | `"a" * 2` | `operator '*' cannot be applied to string and int` |
| Name never declared | `w = 3;` | `undeclared variable 'w'` |
| Read before any value is stored | `int u; int v = u + 1;` | `variable 'u' is used before being initialized` |
| Function or class used as a value | `x = f;` | `'f' is not a variable` |
| Writing a constant (bonus) | `const int C = 1; C = 2;` | `cannot assign to constant 'C'` |
| Never read (warning) | `int unused = 5;` | `warning: variable 'unused' is declared but never used` |

Type rules:
- An `int` may be stored in a `float` (it's converted with `INTTOFLOAT`), but a `float` may not be stored in an `int`.
- Arithmetic needs `int` or `float` operands. `%` needs two `int`s.
- `<` `<=` `>` `>=` need two numbers or two `char`s. `==` and `!=` need two numbers or two values of the same type.
- `&&`, `||` and `!` need `bool`.

At each point where control paths meet, a variable or object must be initialized on every path that reaches that point. For example, `if (flag) then x = 1;` leaves a previously unset `x` unsafe to read when `flag` is unknown. Adding `else x = 2;` guarantees a value. An arm ending in `return` cannot reach the following statement. Defining a function leaves the caller's globals unchanged. A successful call initializes a global if every returning path writes it.

The compiler follows the jumps in the quadruples, using known Boolean results and considering both outcomes of unknown tests. Reads and call requirements in a `for` update are checked after the body is available, at the actual update position in the control-flow graph. An unknown `while` or `for` condition permits zero iterations. A `repeat` body runs at least once. Switch analysis includes direct case entry, fall-through, unmatched selectors and breaks. A case expression that invokes code preserves the original selector value before that code executes. The compiler relates repeated tests of the same stable Boolean, including its negation. Assignments and calls that could change the value cause conservative analysis.

The compiler checks a `for` update after analyzing the body. A previously unset variable must receive a value on every path reaching its update read, including paths through `continue`. A failed operand suppresses follow-up type errors in the enclosing expression. See [`types.md`](types.md) and [`declarations_expressions.md`](declarations_expressions.md).

### Scopes and control flow

Ordinary statement blocks open and close their own scope. A function body reuses its parameter scope, and a `for` loop has its own scope for a variable declared in its start part. An inner declaration hides an outer one only inside its block. Sibling blocks have separate scopes, and closed scopes stay in the printed symbol table.

| Check | Example | Message |
|---|---|---|
| Condition is not `bool` | `if (x) then { }` with `int x` | `condition of 'if' must be bool, got int` (also `while`, `repeat-until`, `for`) |
| `break` outside a loop or switch (bonus) | `break;` | `'break' is not inside a loop or switch` |
| `continue` outside a loop (bonus) | `continue;` | `'continue' is not inside a loop` |
| Duplicate `case` value (bonus) | `case 1: ... case 1:` | `duplicate case value 1` |
| Two `default` labels (bonus) | `default: default:` | `more than one 'default' in a switch` |
| `case` after `default` (bonus) | `default: ... case 2:` | `'case' after 'default' can never be reached; put 'default' last` |
| `case` value of the wrong type | `case "s":` in a `switch` on an `int` | `operator '==' cannot be applied to int and string` |

### Functions, classes and objects

| Check | Example | Message |
|---|---|---|
| Duplicate class | `class A {}` twice | `class 'A' is already declared in this scope` |
| Duplicate function or method | two `f` in one scope | `function 'f' is already declared in this scope` |
| Duplicate parameter | `function f(int a, int a)` | `parameter 'a' is already declared in 'f'` |
| Undeclared class | `new Missing()` | `undeclared class 'Missing'` |
| Undeclared object | `unknown.value = 1;` | `undeclared variable 'unknown'` |
| Undeclared function | `missing(1)` | `undeclared function 'missing'` |
| Wrong argument count | `add(1)` | `function 'add' expects 2 arguments, got 1` |
| Wrong argument type | `add(1, "two")` | `type mismatch in argument 2 of 'add': expected int, got string` |
| Unknown attribute | `c.nope = 1;` | `class 'Counter' has no attribute 'nope'` |
| Unknown method | `c.nope();` | `class 'Counter' has no method 'nope'` |
| Wrong method arguments | `c.add("x")` | `type mismatch in argument 1 of 'Counter.add': expected int, got string` |
| Wrong type written to an attribute | `c.value = "text";` | `type mismatch in assignment to 'value': expected int, got string` |
| Wrong return type | `return "x";` in an `int` function | `type mismatch in return of 'f': expected int, got string` |
| Missing return value | `return;` in an `int` function | `function 'f' must return a value of type int` |
| Reachable path without return | `function int f(bool b) { if (b) then return 1; }` | `function 'f' can finish without returning int` |
| `return` outside a function | `return 3;` | `'return' is only allowed inside a function` |
| `this` outside a class | `this.value` | `'this' can only be used inside a class` |

Bonus checks include invalid or duplicate constructors, ambiguous constructor calls, writes to constant attributes, and reachable exits without a return in typed functions. Constructor selection prefers exact types, followed by the fewest widening conversions. For typed functions, the compiler follows control-flow edges, taking known Boolean branches and conservatively considering both outcomes of unknown conditions. See [`functions_classes.md`](functions_classes.md#5-phase-ii-semantic-checks-and-code-generation) for the complete list. Declaration collection gathers function, method and constructor signatures and repeats until call summaries stabilize, with a bounded number of replays. The final pass checks calls and emits the quadruples.

### Syntax errors and recovery

A syntax error names the unexpected token and, when there are only a few, the tokens that were expected. For a name or literal, the text found is shown too:

```text
line 13: syntax error, unexpected {, expecting then
line 1: syntax error, unexpected identifier, expecting ; (near 'y')
```

The parser uses Bison's `error` token to resume after a `;` or `}` at brace depth zero. Inside a block it skips past inner semicolons until the outer block closes. If the file ends first, parsing stops.

In [`recovery.txt`](../tests/phase2/recovery.txt), the compiler reports syntax errors on lines 1, 3 and 4. It skips `x = 2;` inside the damaged block on line 3 and emits both valid declarations, including the one after the final error.

```text
Quadruples (incomplete)
(=, 1, -, valid)
(=, 3, -, after)
```

The nested recovery tests also verify that scopes and control-flow state are closed when an outer block is discarded. In `block_recovery.txt`, `x` and `after` remain global and the local `a` remains visible in the printed table. Recovery also clears function and class state after a discarded declaration, as shown in `class_recovery` and `methods_recovery`.

---

## 8. Classes and objects

### Supported syntax

This example compiles with no syntax or semantic errors.

```text
class Counter {
    int value;                                // attribute
    const int STEP = 1;                       // constant attribute
    Counter(int start) { value = start; }     // constructor (bonus)
    function int get() { return this.value; } // method
    function increment() { value += STEP; }   // method with no return value
}

Counter c = new Counter(3);   // object declaration and creation
c.value = 10;                 // attribute write
int v = c.value;              // attribute read
c.increment();                // method call as a statement
int g = c.get() * 2;          // method call in an expression
```

- **Class declaration:** `class Name { ... }` holds attributes, methods and constructors in any order.
- **Attributes:** ordinary declarations inside the class body, optionally initialized or `const`.
- **Methods:** functions declared with `function` inside the class. Inside a method, `this.x` names the current object's attribute.
- **Objects:** declared with the class name as their type and created with `new Name(args)`.
- **Member access:** `obj.attr` reads or writes an attribute, `obj.m(args)` calls a method, and chains such as `a.b.c` work.

Full syntax: [`functions_classes.md`](functions_classes.md).

Semantic rules and quadruples: [`functions_classes.md`](functions_classes.md#5-phase-ii-semantic-checks-and-code-generation).

### Class-related tokens

| Token | Role in classes and objects |
|---|---|
| `CLASS` | Starts a class declaration |
| `IDENTIFIER` | Names the class, its attributes and methods, and objects |
| `LBRACE`, `RBRACE` | Enclose the class body |
| `FUNCTION` | Starts a method |
| `LPAREN`, `RPAREN`, `COMMA` | Parameter and argument lists |
| `NEW` | Creates an object |
| `THIS` | The current object inside a method |
| `DOT` | Selects an attribute or method |
| `ASSIGN` and the compound assignment tokens | Write an attribute |
| Type keywords, `CONST`, `SEMICOLON` | Attribute declarations |

### Quadruples for class and object operations

The compiler checks required globals at calls, including requirements and definite writes propagated through nested forward calls. Unreachable reads and calls, including calls at the top level, do not create initialization requirements unless their deferred update is reachable. Field initializer effects apply during object creation. For locally known allocations, the compiler traces reaching object assignments through the control-flow graph and checks field reads against the possible allocation identities, defaults and writes. It also propagates field read requirements and definite field writes through object parameters and their aliases. Global object field requirements and writes, global rebinding, returned-object identities and initialized fields are also propagated across calls. Aliases of `this` retain receiver identity, and a definite write through one parameter can satisfy a read through another when the actual object is shared. Field initializers are checked before constructors, with constructor requirements evaluated against their effects. Methods and constructors may refer to later attributes. The compiler proves definite alias relationships across conditional copies, propagates recursive return summaries from known base cases, and tracks locally known child objects and nested field effects through calls. Object-valued attribute reads emit `GETFIELD` for explicit and implicit receivers. Calls during field initialization check the receiver requirements before later defaults execute. Getter results preserve the identity of object-valued members along nested paths from receivers, parameters and globals. Direct assignments and calls can rebind intermediate or final members while earlier references keep their original identity. Reachability, initialization and alias checks enumerate combinations of stable Boolean bindings. Duplicate class declarations recover without accessing an absent class owner. Analysis tracks paths up to 32 components and splits up to eight stable Boolean bindings per query. Precision can still be lost for longer paths, unresolved recursion, repeated allocations at one instruction, and correlations involving mutable or opaque values. Nested calls preserve earlier variable arguments in temporaries.

The rows are in section 6. For this example:

```text
(NEW, Counter, -, $t2)             object creation: $t2 is the new object
(PARAM, $t2, -, -)                 the constructor receives the object first,
(PARAM, 3, -, -)                   then its arguments
(CALL, Counter.new, 2, -)          2 parameters passed, no result
(=, $t2, -, c)                     the variable c holds the object
(SETFIELD, c, Counter.value, 10)   c.value = 10
(GETFIELD, c, Counter.value, $t3)  int v = c.value  (read)
(PARAM, c, -, -)                   c.increment(): the object is the first parameter
(CALL, Counter.increment, 1, -)
```

`this.value` inside a method uses the same operations with `this` as the object: `(GETFIELD, this, Counter.value, $t1)`. The `Counter.` prefix keeps two classes with a member of the same name apart.

---

## 9. Testing

| Folder | What it holds | Checked by |
|---|---|---|
| `tests/valid/` | Phase I programs with no syntax errors | no syntax errors reported |
| `tests/invalid/` | Programs with syntax or lexical errors | exit code 1 |
| `tests/phase2/recovery.txt` | Several syntax errors in one file | every error reported with its line |
| `tests/phase2/golden/` | Programs with their exact expected output | output and exit code match exactly |
| `tests/phase2/*.c` | Module tests for shared storage, type rules, and functions/classes | all checks pass |

The golden tests for declarations and expressions cover:
- precedence and temporaries (`expressions`);
- compound assignments (`assignments`);
- duplicate declarations, type errors, invalid reads and constant writes (`semantic_errors`);
- rejected writes (`failed_stores`);
- `char` (`chars`);
- variables written but never read (`unread`);
- `int` to `float` conversion, instruction order and rollback after a rejected assignment (`conversions`, `conversion_order`).

Run all 67 checks with `make test` (Linux) or `.\run_tests.bat` (Windows PowerShell). The suite contains 63 program fixtures (11 syntax-valid, 11 syntax-invalid, 41 exact-output), three module tests and a separate recovery check. The `edge_cases` fixture covers long shadowed names, loop-step initialization, invalid parameter types, field-use tracking, duplicate negative cases and integer range consistency. The `return_paths` and `constructor_overloads` fixtures verify reachable returns and overload ranking, including ambiguous calls.

The `submission_valid` and `submission_errors` fixtures check global writes across calls, skipped assignments and reads in loop updates. They also verify that a switch requires a value even with only a default label, and that both Boolean cases cover all possible values without a default. For a file-based demonstration, run the compiler on these inputs from the repository root.

| Input | Syntax errors | Semantic errors | Exit code | What to inspect |
|---|---:|---:|---:|---|
| [`tests/phase2/golden/expressions.txt`](../tests/phase2/golden/expressions.txt) | 0 | 0 | 0 | Multiplication precedes addition. Unused-variable warnings allow success. |
| [`tests/phase2/recovery.txt`](../tests/phase2/recovery.txt) | 3 | 0 | 1 | The symbol table retains `valid` and `after`. |
| [`tests/phase2/golden/semantic_errors.txt`](../tests/phase2/golden/semantic_errors.txt) | 0 | 9 | 1 | The rejected initializer for `v` leaves its initialization flag at 0. |
| [`tests/phase2/golden/classes.txt`](../tests/phase2/golden/classes.txt) | 0 | 0 | 0 | Object creation, field writes and calls through objects. |
| [`tests/phase2/golden/combined.txt`](../tests/phase2/golden/combined.txt) | 0 | 0 | 0 | Scopes, loops, branches and method calls in a single program. |
| [`tests/phase2/golden/class_errors.txt`](../tests/phase2/golden/class_errors.txt) | 0 | 25 | 1 | Required class and member diagnostics. |
| [`tests/phase2/golden/integration_errors.txt`](../tests/phase2/golden/integration_errors.txt) | 0 | 13 | 1 | Invalid uses of void, failed stores, and successful recovery through later valid stores. |

The golden tests for scopes and control flow cover:
- shadowing, sibling blocks, the restored outer name and the `for` scope (`scopes`);
- every loop and `if` form with `break` and `continue` (`control_flow`);
- `switch` tests, fall-through and `default` (`switch`);
- every control-flow semantic check (`control_errors`);
- recovery from a syntax error in a nested block (`block_recovery`);
- conditional initialization and shadowing (`conditional_init`), plus early returns, objects, global writes, loop exits and switch paths (`definite_init`);
- a combined example with declarations, a class and method calls inside nested loops, `switch`, `break`/`continue` and a shadowed name (`combined`).

The golden tests for functions, classes and objects (plus the module test `tests/phase2/classes.c`):
- valid functions with conversions, recursion and void calls (`functions`);
- forward calls, constructor order, field initialization, global reads, complementary tests and argument evaluation (`final_valid`, `final_errors`);
- transitive forward-call effects, unreachable global reads, conditional aliases, and object parameter reads and writes (`transitive_init_valid`, `transitive_init_errors`);
- reachable `for` updates, attribute initializers, aliases of `this`, global object effects, returned objects, and shared parameters (`object_effects_valid`, `object_effects_errors`);
- later-declared class members, constructor and selector evaluation order, conditional aliases, recursive object results and nested field effects (`member_order_valid`, `member_order_errors`);
- duplicate class recovery, early initializer calls, returned member aliases, unreachable calls and correlated Boolean tests (`member_returns_valid`, `member_returns_errors`);
- multi-level object return paths, nested member replacements and multiple independent Boolean predicates (`nested_paths_valid`, `nested_paths_errors`);
- one failing case per function check (`function_errors`);
- valid classes: constructors, chained access, objects as arguments and results, two classes sharing a member name (`classes`);
- one failing case per class and object check (`class_errors`);
- syntax errors inside a method and a function, and the scopes after them (`class_recovery`);
- control flow inside methods and functions: loops, `if`, `switch`, `return` in a branch, a parameter name reused as a local (error) and as a shadowing inner variable (`methods_control`);
- a syntax error inside a nested block of a method, then more code (`methods_recovery`);
- failed calls, member reads, object creation and a void return in a typed function (`integration_errors`).

---

## 10. Bonus features

| Feature | Owner | Status |
|---|---|---|
| Error for assigning to a constant | Mostafa | Done |
| Constructors | Ali | Done: several per class, chosen by their arguments, name checked |
| `int` to `float` conversion quadruples | Mostafa | Done for expressions, stores, arguments, returns and field stores (`INTTOFLOAT`) |
| Extra function and constructor checks | Ali | Done: constructor name and duplicate signature, overload ranking and ambiguity, return-path validation, `const` attributes |
| Extra control-flow checks (`break`/`continue` outside a loop, duplicate `case`, two `default`s, `case` after `default`) | Amira | Done |
| Graphical compiler workbench | — | Implemented with PySide6 |

### Graphical workbench

The optional desktop interface in `gui/` uses Python and PySide6 (Qt Widgets). It launches the compiled Flex/Bison program, sends the source text through standard input, and reads the report and diagnostics from standard output and standard error. It presents the quadruples and symbol table in separate tabs, with search and scope filtering, highlights source syntax, and navigates to the line associated with a selected diagnostic. File open/save, example programs, themes, and text report export support the project demonstration.

See the [setup and testing instructions](../README.md#optional-graphical-workbench). The 14 workbench tests parse every golden fixture and exercise compilation, filtering, diagnostic navigation, stale-result handling, Unicode text, highlighting, file saving and exporting. Tab and Shift+Tab indent and unindent selected lines with one undo step. Windows reads source streams in binary mode so an embedded Ctrl-Z reaches the lexer.
