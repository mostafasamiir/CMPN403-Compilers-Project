# Types and type checks (Phase II)

**Owner:** Mostafa Samir
**Code:** [`src/types.h`](../src/types.h), [`src/types.c`](../src/types.c)
**Test:** [`tests/phase2/types.c`](../tests/phase2/types.c)

This is the shared type contract from `WORKLOAD_PHASE2.md`. Every section uses it: declarations and expressions (Mostafa), control flow conditions (Amira), and calls, fields and objects (Ali). It only decides and reports; it never emits quadruples.

## The pieces

| Name | What it is |
|---|---|
| `Type` | A kind (`TYPE_INT`, `TYPE_FLOAT`, `TYPE_CHAR`, `TYPE_STRING`, `TYPE_BOOL`, `TYPE_VOID`, `TYPE_CLASS`, `TYPE_ERROR`) plus, for a class, the class symbol in `cls`. Two class types are equal only if `cls` is the same symbol. |
| `Expr` | An expression's result: its `type` and `place`, the operand that holds the value (`x`, `5`, `$t3`). |
| `Target` | Something you can assign to: `place` is the variable or field name, `receiver` is the object operand for `obj.x` (NULL for a plain variable), and `symbol` is its entry. |

`TYPE_ERROR` means "this already failed and was reported". Any check that sees it stays quiet, so one mistake gives one message, not a chain of them.

## Rules

**Assignment** (`type_assignable`, used for `=`, initializers, field writes and call arguments):

| Target ← value | Allowed? |
|---|---|
| same type (same class for objects) | yes |
| `float` ← `int` | yes (widening) |
| `int` ← `float` | no |
| anything else, or `void` on either side | no |
| either side `TYPE_ERROR` | yes (already reported) |

**Operators** (`type_binary` / `type_unary`; `op` is the source text):

| Operator | Operands | Result |
|---|---|---|
| `+ - * /` | both numeric | `float` if either is `float`, else `int` |
| `%` | `int`, `int` | `int` |
| `< <= > >=` | both numeric, or `char`, `char` | `bool` |
| `== !=` | both numeric, or the same type (not `void`) | `bool` |
| `&& \|\|` | `bool`, `bool` | `bool` |
| unary `-` | numeric | same type |
| `!` | `bool` | `bool` |

Anything else is a type error. `string + string` is not allowed.

## Which function to call

- **Use `check_assignment`, `check_binary` and `check_unary` in grammar actions.** They report one semantic error when the rule fails, and return the result to pass upward.
- `type_assignable`, `type_binary` and `type_unary` give the same answers without reporting. Use them when you only want to ask.
- **Use `convert_to(value, target_type)` for a checked value with a valid operand.** It emits `(INTTOFLOAT, value, -, $tN)` for widening and returns the converted expression. Other values pass through unchanged. Use the returned operand for arguments, returns and field stores. A successful `check_assignment` alone is insufficient because it also accepts `TYPE_ERROR` to suppress duplicate diagnostics.
- **Use `binary_expr` for mixed comparisons.** It widens the integer operand before comparing. The result type is `bool`, so using the result type as the conversion target would skip the conversion.
- `type_named("Counter")` turns a type written in the source into a `Type`: a built-in keyword or a visible class, otherwise `TYPE_ERROR` (the caller reports "unknown type").
- `type_of_symbol(s)` uses the bound `class_type` first, then the built-in type name. For functions and methods with no return type, pass `NULL` to `insert_symbol`. It stores `"-"`, which resolves to `TYPE_VOID`. The internal label `"void"` also works for these symbols. This lets the checker report an error for `int x = reset();` when `reset` returns nothing.

### Examples

```c
/* x = a + b;  ($1 and $3 are Expr values from the operands) */
Type t = check_binary(@2.first_line, "+", $1.type, $3.type);

/* int n = expr;  */
check_assignment(line, type_of(TYPE_INT), init.type, "initializer of 'n'");

/* x += e;  check the operator, then the store */
Type sum = check_binary(line, "+", target.type, value.type);
check_assignment(line, target.type, sum, "assignment to 'x'");

/* Prepare argument 2 for a call. Skip emission on an earlier error. */
if (!type_is_error(param_type) && !type_is_error(arg.type) && arg.place
    && check_assignment(line, param_type, arg.type, "argument 2 of 'add'")) {
    arg = convert_to(arg, param_type);
    /* Use arg.place for the argument instruction. */
}
```

Messages look like:

```text
line 20: semantic error: operator '*' cannot be applied to string and int
line 25: semantic error: type mismatch in assignment to 'x': expected int, got string
```

## Not decided yet (for the kickoff)

- Whether `if`/`while` conditions must be `bool`, or whether a number is accepted. Amira's call; `type_equal(cond.type, type_of(TYPE_BOOL))` checks it.
