# CMPN403 Project Report: Phase II

Cairo University, Faculty of Engineering. Languages and Compilers (CMP(N)403).

| Member | Section |
|---|---|
| Adam Amr | Lexer, shared storage, diagnostics and compiler output |
| Mostafa Samir | Declarations, types and expressions; assembles this report |
| Amira El Wakeel | Blocks, scopes and control flow |
| Ali Osama | Functions, classes and objects |

> **Assembly status (delete this box before submitting).** Parts marked `TODO(name)` are owed by that member; search for `TODO(` to find them all. Each owner checks their own entries against the compiler's actual output before submission.

---

## 1. Project overview

We designed a small statically typed, C-like language with classes, and built a compiler for it with Flex and Bison. The compiler reads one source file and prints the four outputs the brief asks for:

1. **Syntax errors**, with line numbers. After an error the parser recovers and keeps going, so one run reports several errors.
2. **Semantic errors**, such as undeclared names, type mismatches and writes to constants.
3. **Quadruples** `(op, arg1, arg2, result)`, the intermediate code for the program.
4. **The symbol table**, listing every name with its kind, type, scope and usage.

The language has:
- **Types:** `int`, `float`, `char`, `string`, `bool` and class types.
- **Declarations:** variables and constants.
- **Expressions:** arithmetic, comparison and logical.
- **Assignments:** simple and compound, plus `++`/`--`.
- **Control flow:** `if-then-else`, `while`, `repeat-until`, `for` and `switch`, with nested block scopes.
- **Functions and classes:** functions, and classes with attributes, methods and constructors.

The full syntax is in [`language_spec.md`](language_spec.md).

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
(/, $t1, 2.0, $t2)
(=, $t2, -, avg)
(>, avg, 2, $t3)
(==, a, b, $t4)
(NOT, $t4, -, $t5)
(&&, $t3, $t5, $t6)
(=, $t6, -, big)
(=, 10, -, LIMIT)
Symbol table
ID Name Kind Type Scope Line Initialized Used Owner Members Signature
1 a variable int 0 1 1 1 0 0 -
2 b variable int 0 1 1 1 0 0 -
3 avg variable float 0 2 1 1 0 0 -
4 big variable bool 0 3 1 0 0 0 -
5 LIMIT constant int 0 4 1 0 0 0 -
```

The rejected assignment on line 5 produces no quadruples, and the header says `(incomplete)` because the program has an error.

---

## 2. Tools and technologies

| Tool | Version used | Purpose |
|---|---|---|
| Flex (`win_flex` on Windows) | 2.6.4 | Generates the lexer from `src/lexer.l` |
| GNU Bison (`win_bison` on Windows) | 3.8.2 | Generates the LALR(1) parser from `src/parser.y` |
| GCC (MinGW-w64 on Windows) | 16.2.0 | Compiles the generated C with the C modules, as `-std=gnu11 -Wall -Wextra` |
| C (GNU C11) | | Semantic modules: symbol table, quadruples, types, checks |
| GNU Make / `build.bat` | | Build on Linux / Windows |
| `make test` / `run_tests.bat` | | Test runners on Linux / Windows |
| Git and GitHub | | Version control; every change merged through a reviewed pull request |

> `TODO(Adam)`: confirm the Linux versions of Flex, Bison and GCC used for the final build.

### Source files

| File | Owner | Role |
|---|---|---|
| `src/lexer.l` | Adam | Tokens, literals, comments, lexical errors |
| `src/parser.y` | all four, one section each | Grammar, semantic actions, error recovery, `main` |
| `src/compiler.c`, `compiler.h` | Adam | Symbol table, scopes, quadruple list, diagnostics, report |
| `src/types.c`, `types.h` | Mostafa | Types and the shared type-compatibility rules |
| `src/semantics.c`, `semantics.h` | Mostafa | Declarations, variable checks, expressions, assignments |

> `TODO(Amira, Ali)`: add your C modules here if you create any.

---

## 3. Building and running

```text
make                      # Linux: build ./compiler
build.bat                 # Windows: build compiler.exe

./compiler program.txt    # compile a file
./compiler < program.txt  # or read standard input
```

Diagnostics go to standard error and the report to standard output. The exit code is **0** for a program with no errors, **1** if there is any lexical, syntax or semantic error, and **2** if the file can't be opened or the command line is wrong. Warnings don't change the exit code.

---

## 4. Tokens

The lexer returns these tokens to the parser. The names are the ones in `src/lexer.l` and `src/parser.y`; [`tokens.md`](tokens.md) is kept in sync with them.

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

Every name declared in the program gets one row, and rows are kept after their scope closes, so the printed table shows the whole program.

| Column | Meaning |
|---|---|
| ID | Unique symbol number, in declaration order |
| Name | The name as written |
| Kind | `variable`, `constant`, `parameter`, `function`, `class`, `attribute`, `method`, `object` or `constructor` |
| Type | `int`, `float`, `char`, `string`, `bool`, a class name, or `<error>` if the declared type doesn't exist |
| Scope | ID of the scope it was declared in; `0` is the global scope |
| Line | Source line of the declaration |
| Initialized | `1` once a value has been stored in it |
| Used | `1` once its value has been read |
| Owner | For an attribute, method or constructor: the ID of its class, else `0` |
| Members | For a class: the ID of the scope holding its members, else `0` |
| Signature | For a function, method or constructor: its parameter types, else `-` |

Lookup starts in the innermost scope and moves outward, so an inner declaration hides an outer one with the same name.

> `TODO(Adam)`: check this table against `compiler.c`.
> `TODO(Ali)`: add a real example showing a class, its attributes and methods, with Owner, Members and Signature filled in.

---

## 6. Quadruples

Each quadruple is `(op, arg1, arg2, result)`.
- **Empty operand:** written `-`.
- **Temporaries and labels:** `$t1, $t2, ...` and `$L1, $L2, ...`. The `$` keeps them apart from user names.
- **Literals:** written as in the source, e.g. `2`, `2.0`, `'a'`, `"hi"`, `true`.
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

Statements reuse these operations:

| Source | Quadruples |
|---|---|
| `int x = e;` or `x = e;` | code for `e`, then `(=, e, -, x)` |
| `x += e;` (also `-=` `*=` `/=` `%=`) | `(+, x, e, x)` |
| `x++;` / `x--;` | `(+, x, 1, x)` / `(-, x, 1, x)` |

Operators are emitted when the parser reduces them, so the order follows precedence and associativity. For `x = a + b * c;`:

```text
(*, b, c, $t1)
(+, a, $t1, $t2)
(=, $t2, -, x)
```

A statement that fails a semantic check emits nothing, including the code for its right-hand side, and the report then says `Quadruples (incomplete)`.

### Control flow

> `TODO(Amira)`: one row per operation, each with a real example from the compiler:
> - labels, conditional and unconditional jumps;
> - how `if-then-else`, `while`, `repeat-until`, `for` and `switch` are laid out;
> - where `break` and `continue` jump.

### Functions, classes and objects

> `TODO(Ali)`: one row per operation, each with a real example from the compiler: parameters and calls, return, object creation, attribute load and store, method calls and `this`.

---

## 7. Semantic checks

### Declarations, types and expressions

| Check | Example | Message |
|---|---|---|
| Declared twice in the same scope | `int a; int a;` | `'a' is already declared in this scope` |
| Unknown class used as a type | `Missing obj;` | `unknown type 'Missing'` |
| Initializer of the wrong type | `int n = "hi";` | `type mismatch in initializer of 'n': expected int, got string` |
| Assignment of the wrong type | `n = 1.5;` | `type mismatch in assignment to 'n': expected int, got float` |
| Operator on the wrong types | `"a" * 2` | `operator '*' cannot be applied to string and int` |
| Name never declared | `w = 3;` | `undeclared variable 'w'` |
| Read before any value is stored | `int u; int v = u + 1;` | `variable 'u' is used before being initialized` |
| Function or class used as a value | `x = f;` | `'f' is not a variable` (`TODO(Ali)`: reports "undeclared" until functions are registered) |
| Writing a constant (bonus) | `const int C = 1; C = 2;` | `cannot assign to constant 'C'` |
| Never read (warning) | `int unused = 5;` | `warning: variable 'unused' is declared but never used` |

Type rules:
- An `int` may be stored in a `float`, but a `float` may not be stored in an `int`.
- Arithmetic needs `int` or `float` operands. `%` needs two `int`s.
- `<` `<=` `>` `>=` need two numbers or two `char`s. `==` and `!=` need two numbers or two values of the same type.
- `&&`, `||` and `!` need `bool`.

Each mistake is reported once. An expression that already failed is passed on silently, so it doesn't cause a chain of follow-up errors. Full rules: [`types.md`](types.md) and [`declarations_expressions.md`](declarations_expressions.md).

### Scopes and control flow

> `TODO(Amira)`: checks and messages for blocks, conditions, `break`/`continue` and `switch`.

### Functions, classes and objects

> `TODO(Ali)`: checks and messages for duplicate or undeclared classes and objects, calls with the wrong number or types of arguments, unknown attributes and methods, and `return` types.

### Syntax errors and recovery

A syntax error names the unexpected token and, when there are only a few, the tokens that were expected. For a name or literal, the text found is shown too:

```text
line 13: syntax error, unexpected {, expecting then
line 1: syntax error, unexpected identifier, expecting ; (near 'y')
```

After a syntax error, the parser skips to the next `;` or `}` and carries on (panic-mode recovery with Bison's `error` token), so one run reports several errors.

> `TODO(Adam)`: check this, and add recovery inside blocks if it changes.

---

## 8. Classes and objects

### Supported syntax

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

> `TODO(Ali)`: check this list against the final grammar.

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

> `TODO(Ali)`: the quadruples for object creation, attribute read and write, method calls and `this`, each with a real example. They can point to the rows in section 6.

---

## 9. Testing

| Folder | What it holds | Checked by |
|---|---|---|
| `tests/valid/` | Phase I programs with no syntax errors | no syntax errors reported |
| `tests/invalid/` | One syntax or lexical error per file | exit code 1 |
| `tests/phase2/recovery.txt` | Several syntax errors in one file | every error reported with its line |
| `tests/phase2/golden/` | Programs with their exact expected output | output and exit code match exactly |
| `tests/phase2/*.c` | Module tests for the shared storage and the type rules | all checks pass |

The golden tests for declarations and expressions cover:
- precedence and temporaries (`expressions`);
- compound assignments (`assignments`);
- every semantic error once (`semantic_errors`);
- rejected writes (`failed_stores`);
- `char` (`chars`);
- variables written but never read (`unread`).

Run every test with `make test` (Linux) or `run_tests.bat` (Windows).

> `TODO(Amira, Ali)`: add a line for your golden tests.

---

## 10. Bonus features

| Feature | Owner | Status |
|---|---|---|
| Error for assigning to a constant | Mostafa | Done |
| Warning for variables never read | Mostafa | Done |
| Constructors | Ali | Syntax done; `TODO(Ali)`: semantic actions |
| `int` to `float` conversion quadruples | Mostafa | `TODO(Mostafa)` |
| Extra control-flow checks (e.g. `break` outside a loop, duplicate `case`) | Amira | `TODO(Amira)` |
| Extra function and constructor checks | Ali | `TODO(Ali)` |
