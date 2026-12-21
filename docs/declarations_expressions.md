# Declarations, Assignments & Expressions

**Section owner:** Mostafa Samir (Member 2)
**Grammar:** `src/parser.y`, section *Member 2: Program / Declarations / Expressions / Precedence*
**Tests:** `tests/valid/01_declarations.txt`, `02_expressions.txt`, `03_assignment.txt`, `tests/invalid/syntax_errors_01_declarations.txt`, `syntax_errors_02_expressions.txt`

This section defines the start symbol, types, variable and constant declarations, assignment statements, and expressions. Token names come from [`tokens.md`](tokens.md).

---

## 1. Supported syntax

### Program
A program is any sequence of top-level items: statements, function definitions and class declarations, in any order. An empty file is a valid program.

### Types
| Keyword | Token | Meaning |
|---|---|---|
| `int` | `INT` | integer |
| `float` | `FLOAT_TYPE` | floating point |
| `char` | `CHAR_TYPE` | single character |
| `string` | `STRING_TYPE` | string |
| `bool` | `BOOL_TYPE` | boolean |
| *ClassName* | `IDENTIFIER` | an object of a user-defined class |

### Declarations
```text
int count;                      // variable, no initial value
float rate = 1.5;               // variable with initial value
int a, b = 2, c;                // several variables in one declaration
int total = a + b * c;          // any expression can be an initializer
const int LIMIT = 10;           // constant: one name, value is required
Counter c = new Counter();      // class-typed variable
```

### Assignment
```text
x = 5;            x += 2;     x -= 1;     x *= 3;     x /= 2;     x %= 4;
i++;              i--;
obj.attr = 5;     obj.inner.value = 1;    counter.count++;
```
`++` and `--` are **postfix statements only**. They can't appear inside an expression (`y = x++;` is a syntax error). Assignment is also a statement, not an expression, so `a = b = c;` is not allowed.

### Expressions
| Kind | Operators / forms |
|---|---|
| Arithmetic | `+  -  *  /  %` |
| Relational | `<  <=  >  >=` |
| Equality | `==  !=` |
| Logical | `&&  \|\|  !` |
| Unary | `-x`, `!x` |
| Grouping | `( expression )` |
| Operands | literals (`42`, `3.5`, `'c'`, `"text"`, `true`), variables, `this`, function calls `f(a, b)`, member access `obj.attr`, method calls `obj.m(a)`, object creation `new C(a)` |

---

## 2. Precedence and associativity

From **lowest** to **highest**:

| Level | Operators | Associativity | Example | Parsed as |
|---|---|---|---|---|
| 1 | `\|\|` | left | `a \|\| b && c` | `a \|\| (b && c)` |
| 2 | `&&` | left | `a && b == c` | `a && (b == c)` |
| 3 | `==  !=` | left | `a == b < c` | `a == (b < c)` |
| 4 | `<  <=  >  >=` | left | `a < b + c` | `a < (b + c)` |
| 5 | `+  -` | left | `a - b - c` | `(a - b) - c` |
| 6 | `*  /  %` | left | `2 + 3 * 4` | `2 + (3 * 4)` |
| 7 | unary `-`  `!` | right | `-a * b` | `(-a) * b` |

The parser groups operators according to this table. It was checked by tracing the parser's reductions for `2 + 3 * 4`, `-a * b`, `a - b - c` and `a || b && c`.

### How it is implemented
The `expression` rule is written in the short, **ambiguous** form (`expression : expression PLUS expression | …`). On its own this causes shift/reduce conflicts (Lecture 04, *Ambiguity*). Instead of rewriting the grammar into `expr → term → factor` levels, the conflicts are resolved by yacc's precedence declarations (Lecture 08, *Precedence & Associativity Ambiguity*):

```yacc
%left OR
%left AND
%left EQUAL NOT_EQUAL
%left LESS LESS_EQUAL GREATER GREATER_EQUAL
%left PLUS MINUS
%left MULTIPLY DIVIDE MODULO
%right NOT UMINUS
```

- A later line binds tighter.
- `%left` makes `a - b - c` group as `(a - b) - c`.
- `MINUS` is used for both subtraction and negation. The unary rule takes the higher precedence of the pseudo-token `UMINUS` through `%prec UMINUS`, so `-a * b` is `(-a) * b`.

**Result:** this section builds with **0 shift/reduce and 0 reduce/reduce conflicts**.

---

## 3. Interface contract for other sections

Other members' rules connect to this section through these non-terminals. Keep the names and shapes as they are.

| Non-terminal | Contract | Used by |
|---|---|---|
| `program` | Start symbol: `program : %empty \| program top_item` | — |
| `top_item` | `var_decl SEMICOLON \| statement \| function_decl \| class_decl` | Members 3 and 4 provide `statement`, `function_decl`, `class_decl` |
| `type` | Built-in types **plus `IDENTIFIER`** (class names) | function return/parameter types, class fields |
| `var_decl` | Declaration **without** the trailing `;` | Member 3: `declaration_list` (declarations at the start of a block) and the `for` initializer; Member 4: `class_member` (attributes); and `top_item : var_decl SEMICOLON` (global declarations) |
| `assignment` | Assignment / `++` / `--` **without** the trailing `;` | Member 3: `statement : assignment SEMICOLON` and the `for` update |
| `lvalue` | `IDENTIFIER \| member_access` | — |
| `expression` | Full expression | conditions, arguments, `return`, `case` labels |
| `primary` | References `call`, `member_access`, `method_call`, `object_creation` | Member 4 defines these |

### Why `type : IDENTIFIER` doesn't conflict
Both `Counter c;` (declaration) and `x = 1;` / `f();` (statements) start with an `IDENTIFIER`. Yacc is LALR(1), so it chooses using the **next** token. A second `IDENTIFIER` means a declaration, and `=`, `(`, `.`, `++` or `--` means a statement.

### Why left recursion
List rules (`program`, `declarator_list`) are left-recursive. Top-down parsers can't use left recursion, but yacc is bottom-up, where left recursion is the preferred form because it keeps the parse stack small.

---

## 4. Temporary stubs (removed)

While the sections were being written, the bottom of `parser.y` had a **TEMPORARY STUBS** block with minimal versions of the other members' rules, so this section could build and be tested on its own. After all sections were merged, every stub was **deleted** and replaced by its owner's real rules. Bison merges rules with the same name, so a forgotten stub would have shown up as reduce/reduce conflicts; the final parser has **0 conflicts**.

---

## 5. Tests

| File | Expected | What it checks |
|---|---|---|
| `valid/01_declarations.txt` | no syntax errors | all types, multiple declarators, constants, class-typed variables |
| `valid/02_expressions.txt` | no syntax errors | every operator, precedence, unary operators, parentheses, all literals, calls and member access in expressions |
| `valid/03_assignment.txt` | no syntax errors | `=` and compound operators, `++`/`--`, attribute assignment, call statements |

The `valid/` files were written for Phase I and test syntax only. They use names they never declare (`r`, `x`, `obj`), so they now also report semantic errors; the runners check only that they have no syntax errors.
| `invalid/syntax_errors_01_declarations.txt` | `line 10: syntax error, unexpected ;, expecting =`, exit 1 | `const` without a value |
| `invalid/syntax_errors_02_expressions.txt` | `line 10: syntax error, unexpected ;`, exit 1 | missing right operand |

Each invalid file has **one** error, so it prints exactly one message. The parser recovers after an error and keeps going; `tests/phase2/recovery.txt` checks a file with several errors.

These inputs were also checked and are all rejected: `int = 5;`, `x = (2 * 3;`, `x == ;`, `int x` (missing `;`), `const LIMIT = 3;`, `x = 3 4;`, `int a,, b;`, `x = a +* b;`, `5 = x;`.

Run them:
```text
make test          # Linux / WSL
run_tests.bat      # Windows
```

---

## 6. Phase II: checks and quadruples

The grammar actions in this section call [`src/semantics.c`](../src/semantics.c), which uses the type rules in [`types.md`](types.md).

### Semantic checks

| Check | Example | Message |
|---|---|---|
| Declared twice in the same scope | `int a; int a;` | `'a' is already declared in this scope` |
| Unknown class used as a type | `Missing obj;` | `unknown type 'Missing'` |
| Initializer or assignment of the wrong type | `int n = "hi";` | `type mismatch in initializer of 'n': expected int, got string` |
| Operator applied to the wrong types | `"a" * 2` | `operator '*' cannot be applied to string and int` |
| Name never declared | `w = 3;` | `undeclared variable 'w'` |
| Read before any value is stored | `int u; int v = u + 1;` | `variable 'u' is used before being initialized` |
| Writing a constant (bonus) | `const int C = 1; C = 2;` | `cannot assign to constant 'C'` |
| Function or class used as a value | `x = f;` (f is a function) | `'f' is not a variable` |
| Never read (warning) | `int unused = 5;` | `warning: variable 'unused' is declared but never used` |

- **Errors are reported once.** An expression that already failed is passed on as "error" and causes no further messages.
- **Unused variables are a warning.** They're printed but not counted, so they don't make the run fail. Only reads count as uses, so a variable that is only ever assigned is still reported. `x++` and `x += e` read the old value, so they count as uses.
- **Definite initialization** requires a write on every path reaching a read. For example, after `int x; if (flag) then x = 1;` the compiler rejects `x++;` when `flag` is unknown. Adding `else x = 2;` makes the read valid. Shadowed declarations are distinct bindings. Function definitions preserve global initialization state until a call guarantees a write. See [control flow](control_flow_blocks.md) and [functions](functions_classes.md).

### Quadruples

Each operator is emitted into a new temporary when its rule is reduced, so the order follows precedence.

| Source | Quadruples |
|---|---|
| `int x = e;` / `x = e;` | `(=, e, -, x)` |
| `a + b` (also `- * / %`, `< <= > >= == !=`, `&& \|\|`) | `(+, a, b, $tN)` |
| `-a` | `(NEG, a, -, $tN)` |
| `!a` | `(NOT, a, -, $tN)` |
| `x += e` (also `-= *= /= %=`) | `(+, x, e, x)` |
| `x++` / `x--` | `(+, x, 1, x)` / `(-, x, 1, x)`; `1.0` for a `float` |
| an `int` `a` used as a `float` (bonus) | `(INTTOFLOAT, a, -, $tN)`, then `$tN` is used instead of `a` |

**Conversion (bonus):** an `int` operand meeting a `float` in arithmetic or a comparison, or an `int` stored in a `float`, is converted first. Literals are converted too (`(INTTOFLOAT, 2, -, $t1)`), as in the lectures' unoptimized intermediate code. `convert_to` in `semantics.h` does it, so calls, returns and field stores can reuse it.

Example, `x = a + b * c;`:

```text
(*, b, c, $t1)
(+, a, $t1, $t2)
(=, $t2, -, x)
```

- **Failed assignments and initializers** discard their temporary calculations and leave the destination's initialization flag unchanged, including failures in calls, object creation and member access. In a comma-separated declaration, earlier valid initializers keep their instructions.
- **Float operands** use enough significant digits to preserve the value read by the lexer.
- **Shadowed names:** a name declared again in an inner scope appears as `x#7` (its symbol ID), so the two stay distinct.
- **`&&` and `||`** are emitted as plain operators; they don't short-circuit.

### Tests

[`tests/phase2/golden/`](../tests/phase2/golden) holds programs with their exact expected output: diagnostics, quadruples and symbol table.

Both test runners also check the compiler's exit code. A nonzero syntax or semantic error count in the expected report requires exit code 1. Warnings alone require exit code 0.

| File | Checks |
|---|---|
| `expressions.txt` | precedence, parentheses, unary and logical operators, temporaries, unused warnings |
| `assignments.txt` | compound assignments, `++`/`--`, `int` to `float`, constants |
| `semantic_errors.txt` | one of each error above, reported once each, plus the resulting table |
| `failed_stores.txt` | rejected writes, uninitialized updates, temporary numbering after errors, float precision |
| `chars.txt` | `char` declarations, copies and comparisons; `char` rejected in arithmetic, `++` and as `int` or `string` |
| `unread.txt` | variables only ever assigned stay in the table and get the unused warning; `x++` and `x += e` count as reads |
| `conversions.txt` | `INTTOFLOAT` in stores, mixed arithmetic and comparisons, compound assignment and `float` `++`; none for `int` only |
| `conversion_order.txt` | integer versus mixed division, widening a computed divisor, rejected narrowing and `float` decrement |

### Integration with other sections

- Calls, member access, `new` and `this` supply typed operands through the [class and function module](functions_classes.md). Failed expressions carry `TYPE_ERROR` and no operand. They leave the destination's initialization flag unchanged.
- Parameters and class types use the shared symbol table and type checks. Explicit field reads and writes emit `GETFIELD` and `SETFIELD`.
- [Block scopes](control_flow_blocks.md) isolate shadowed variables and restore the outer binding on exit.
- The [integration regression](../tests/phase2/golden/integration_errors.txt) checks failed calls, field access, object creation, and successful stores after earlier errors.
