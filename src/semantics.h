#ifndef SEMANTICS_H
#define SEMANTICS_H

/*
 * Declarations, variables, assignments and expressions (owner: Mostafa).
 * The grammar actions in Member 2's section of parser.y call these, so
 * the rules stay one line each. Type rules come from types.h.
 * Quadruples emitted here are listed in docs/types.md.
 */

#include "types.h"

/* `type` rule: a built-in keyword or a class name. Reports an unknown
 * class name once and returns TYPE_ERROR. */
Type declared_type(const char *name, int line);

/* Declare one variable or constant of `type`. `init` is NULL when there
 * is no initializer. Reports a duplicate in the current scope and an
 * incompatible initializer, and emits (=, value, -, name).
 * Both declare_variable and assign return false when the parser
 * should discard the right-hand side's temporary instructions. */
bool declare_variable(const char *name, Type type, bool is_constant,
                      const Expr *init, int line);

/* The operand that names `s` in quadruples: its name, or name#ID when an
 * earlier symbol has the same name. */
const char *symbol_place(const Symbol *s);

/* Operands of an expression. */
Expr literal(TypeKind kind, const char *text);
Expr int_literal(long value);
Expr float_literal(double value);
Expr read_variable(const char *name, int line);
/* Placeholder for rules whose actions belong to another section and are
 * not written yet: a silent TYPE_ERROR, so no follow-up errors appear. */
Expr unresolved(void);

/* Operators: check the types, then emit into a new temporary.
 *   binary  (op, left, right, $tN)     op is the source text: + < && ...
 *   unary   (NEG, x, -, $tN)  for -    (NOT, x, -, $tN)  for ! */
Expr binary_expr(int line, const char *op, Expr left, Expr right);
Expr unary_expr(int line, const char *op, Expr operand);

/* Bonus: an int value used where a float is needed is converted first,
 *   (INTTOFLOAT, value, -, $tN)
 * and the float temporary is returned. Any other value comes back
 * unchanged. Call it after the type check passes, before using the
 * value: binary operators, stores, and (Member 4) arguments, returns
 * and field stores. */
Expr convert_to(Expr value, Type target);

/* Assignment targets and statements.
 *   x = e      (=, e, -, x)
 *   x += e     (+, x, e, x)       and likewise -= *= /= %=
 *   x++ / x--  (+, x, 1, x) / (-, x, 1, x), using 1.0 for floats */
Target write_target(const char *name, int line);
bool assign(int line, Target target, const char *op, Expr value);
void update(int line, Target target, const char *op);

/* After the whole program: warn about variables, constants and objects
 * that are never read. */
void report_unused(void);

#endif
