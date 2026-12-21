#ifndef TYPES_H
#define TYPES_H

/*
 * Shared type module (owner: Mostafa). The contract other sections use
 * for types, expression results, assignment targets and type checks.
 * See docs/types.md for the rules and examples.
 */

#include "compiler.h"

typedef enum {
    TYPE_ERROR,     /* an expression that already failed a check */
    TYPE_VOID,      /* result of a function with no return type   */
    TYPE_INT,
    TYPE_FLOAT,
    TYPE_CHAR,
    TYPE_STRING,
    TYPE_BOOL,
    TYPE_CLASS      /* an object; `cls` says which class          */
} TypeKind;

/* A type. Two class types are the same only if `cls` is the same class
 * symbol, so classes with equal names in different scopes stay apart. */
typedef struct {
    TypeKind kind;
    const Symbol *cls;  /* the CLASS_SYMBOL, only for TYPE_CLASS */
} Type;

/* The result of an expression: its type and the operand that holds its
 * value (a variable name, literal text or a $t temporary). When
 * type.kind is TYPE_ERROR, `place` may be NULL and nothing should be
 * emitted or reported for it again. */
typedef struct {
    Type type;
    const char *place;
    const char *literal_text; /* known literal value, including unary minus */
} Expr;

/* Something that can be assigned to.
 *   x        place = "x", receiver = NULL
 *   obj.x    place = "x", receiver = operand holding obj
 * `symbol` is the variable or attribute entry (NULL after an error). */
typedef struct {
    Type type;
    const char *place;
    const char *receiver;
    Symbol *symbol;
} Target;

/* ---- Building and naming types ---------------------------------- */
Type type_of(TypeKind kind);            /* any kind except TYPE_CLASS */
Type type_of_class(const Symbol *cls);
Type type_error(void);
bool type_is_error(Type t);
bool type_is_numeric(Type t);           /* int or float */
bool type_equal(Type a, Type b);
const char *type_name(Type t);         /* "int", "Counter", "<error>" */

/* A type written in the source: a built-in name, or the name of a
 * visible class. Anything else gives TYPE_ERROR (no diagnostic; the
 * caller reports the unknown type). */
Type type_named(const char *name);

/* Resolve a class or built-in type. Functions and methods with no
 * declared return type yield TYPE_VOID. */
Type type_of_symbol(const Symbol *s);

/* ---- Rules (no diagnostics) ------------------------------------- */
/* Can a value of type `value` be stored in `target`? Same type, or an
 * int into a float. Always true if either side is an error. */
bool type_assignable(Type target, Type value);

/* Result type of `left op right` / `op operand`, or TYPE_ERROR.
 * op is the source text: + - * / % < <= > >= == != && || and - ! */
Type type_binary(const char *op, Type left, Type right);
Type type_unary(const char *op, Type operand);

/* ---- Checks (report one semantic error on failure) -------------- */
/* Assignment, initializer, field write or call argument. `context`
 * names the place in the message, e.g. "assignment to 'x'" or
 * "argument 2 of 'add'". Returns whether the value is assignable. */
bool check_assignment(int line, Type target, Type value, const char *context);

/* Like type_binary/type_unary, but report an error when the operator
 * does not accept the operand types. No error is reported when an
 * operand is already TYPE_ERROR (it was reported before). */
Type check_binary(int line, const char *op, Type left, Type right);
Type check_unary(int line, const char *op, Type operand);

#endif
