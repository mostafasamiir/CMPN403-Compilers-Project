# Phase I Workload Division

**Deadline: Week 11.** Deliverable: `src/lexer.l` + `src/parser.y`.

## How to Pick a Role

1. Read all 4 roles below.
2. Put your name in the **Claimed by** field of the role you want, then commit and push (or comment in the group chat).
3. First come, first served. If two people want the same role, discuss it in the group.
4. Once all 4 roles are claimed, copy the names into the **Team** table in `README.md`.

---

## Step 0: Everyone Together (first 1–2 days)

These must be done **before** anyone writes grammar rules:

- [x] Agree on the language syntax and write it in `docs/language_spec.md`
  - data types (e.g. int, float, char, string, bool)
  - how declarations, constants, blocks, functions and classes look
  - statement terminator and block delimiters
- [x] Agree on **all token names** and list them in `docs/tokens.md`
- [x] Agree on the shared non-terminal names used across sections (`program`, `statement`, `statement_list`, `block`, `expression`, `type`)
- [x] Set up the GitHub repo, branches, and make sure everyone can build an empty project

---

## Member 1: Lexer & Integration

**Claimed by:** Adam Amr (@Adam-Amr1)

**Files:** `src/lexer.l`, `Makefile`, `build.bat`, `run_tests.bat`, `README.md`, `docs/tokens.md`

### Tasks
- [x] Keywords (data types, `const`, `if`, `else`, `while`, `repeat`, `until`, `for`, `switch`, `case`, `default`, `break`, `continue`, `return`, `function`, `class`, `new`, `this`, …)
- [x] Operators: arithmetic, relational, logical, assignment, `.` (dot), unary
- [x] Delimiters: `( ) { } [ ] ; , :`
- [x] Literals: integer, float, char, string, boolean
- [x] Identifiers
- [x] Single-line and multi-line comments
- [x] Whitespace handling and **line number tracking** (for error messages)
- [x] Rule for unknown or invalid characters (report the line number)
- [x] Build scripts (`build.bat`, `Makefile`) and test runner (`run_tests.bat`)
- [x] Set up the `parser.y` skeleton with the marked sections for each member
- [x] **Merge** everyone's sections, run all tests after each merge, and report conflicts to the section owner
- [x] Write `docs/tokens.md` (token + description table, a required deliverable)

### Tests
- [x] Lexer edge cases (comments, literals, invalid characters)
- [x] `tests/valid/10_full_program.txt` (a program that uses every feature)

---

## Member 2: Declarations & Expressions

**Claimed by:** Mostafa Samir (@mostafasamiir)

**Section in** `src/parser.y`: *Program / Declarations / Expressions / Precedence*

### Tasks
- [x] Top-level `program` rule
- [x] Data `type` rule
- [x] Variable declarations (with and without initialization, several in one line if supported)
- [x] Constant declarations
- [x] Assignment statements
- [x] Arithmetic expressions (`+ - * / %`, parentheses)
- [x] Relational expressions (`== != < > <= >=`)
- [x] Logical expressions (`&& || !`)
- [x] Unary minus, increment and decrement (if supported)
- [x] **Precedence and associativity table** (`%left`, `%right`, `%nonassoc`)
- [x] Agree with Member 4 on how function calls and `obj.attr` / `obj.method()` fit inside `expression`

### Tests
- [x] `tests/valid/01_declarations.txt`
- [x] `tests/valid/02_expressions.txt`
- [x] `tests/valid/03_assignment.txt`
- [x] `tests/invalid/syntax_errors_01_declarations.txt`
- [x] `tests/invalid/syntax_errors_02_expressions.txt`

---

## Member 3: Control Flow & Blocks

**Claimed by:** Amira El Wakeel (@amiraelwakeel)

**Section in** `src/parser.y`: *Statements / Blocks / Control Flow*

### Tasks
- [x] `statement` and `statement_list` rules
- [x] `block` rule: nested scopes with declarations at the start
- [x] `if-then` / `if-then-else`, and resolve the **dangling-else** conflict
- [x] `while` loop
- [x] `repeat-until` loop
- [x] `for` loop
- [x] `switch` with `case` / `default`
- [x] `break` / `continue`
- [x] Agree with Member 2 on how `statement` and `block` connect to declarations

### Tests
- [x] `tests/valid/04_if_else.txt` (including nested if-else)
- [x] `tests/valid/05_loops.txt`
- [x] `tests/valid/06_switch.txt`
- [x] `tests/valid/07_blocks_scopes.txt`
- [x] `tests/invalid/syntax_errors_03_control_flow.txt`

---

## Member 4: Functions, Classes & Objects

**Claimed by:** Ali Osama (@ali0sama)

**Section in** `src/parser.y`: *Functions / Classes & Objects*

### Tasks
**Functions**
- [x] Function declaration (return type, name, parameter list, body)
- [x] Empty and multiple parameters
- [x] `return` statement (with and without a value)
- [x] Function calls with an argument list (as a statement and inside expressions)

**Classes & Objects**
- [x] Class declaration with a class name
- [x] Data members (attributes) inside classes
- [x] Member functions (methods) inside classes
- [x] Object declaration and instantiation (e.g. `new ClassName(...)`)
- [x] Attribute access and modification with `.` (read and assign)
- [x] Method calls through objects
- [x] **[Bonus]** Constructors

### Tests
- [x] `tests/valid/08_functions.txt`
- [x] `tests/valid/09_classes_objects.txt`
- [x] `tests/invalid/syntax_errors_04_functions.txt`
- [x] `tests/invalid/syntax_errors_05_classes.txt`

---

## Timeline (suggested)

| When | Milestone |
|---|---|
| Days 1–2 | Step 0 done: language spec + token names agreed |
| End of week 1 | Lexer done, `parser.y` skeleton pushed, each member's rules started |
| End of week 2 | Every section done with its own tests passing |
| Week before deadline | Full integration, **zero unresolved conflicts**, all tests pass, docs finished |
| Week 11 | Submit Phase I |

## Rules

- Only edit **your own section** of `parser.y`. For changes in someone else's section, ask them first.
- Never push generated files (`lex.yy.c`, `parser.tab.*`, `*.exe`).
- Every PR must build cleanly and pass all tests.
- Shift/reduce or reduce/reduce conflicts are fixed by the **owner of the rules involved**.
- Say in the group chat when you're blocked. Don't wait until the deadline.
