#ifndef CLASSES_H
#define CLASSES_H

/*
 * Functions, classes and objects (owner: Ali).
 * The grammar actions in Member 4's section of parser.y call these, so the
 * rules stay one line each. Types come from types.h (Mostafa) and symbols
 * from compiler.h (Adam). The quadruples emitted here are listed in
 * docs/functions_classes.md.
 */

#include "types.h"

/* The result of `receiver.name`, before it is read or written. It is
 * resolved once, so a read (field_load) and a write (field_target) report
 * the same errors. */
typedef struct {
    Expr receiver;       /* the object: its type and operand           */
    Symbol *field;       /* the attribute entry, NULL after an error   */
    const char *place;   /* "Class.name", the field as quadruples show */
    Type type;           /* the attribute's type                       */
    int line;
} FieldRef;

/* ---- Functions and methods -------------------------------------- */

/* Called right after `function [type] name (`. Registers the function (or
 * the method, inside a class) in the current scope and opens a scope for
 * its parameters. `return_type` is TYPE_VOID when none was written. */
void begin_function(const char *name, Type return_type, int line);

/* One `type name` parameter, in the scope opened by begin_function. */
void declare_parameter(Type type, const char *name, int line);

/* Called right after `)`. Stores the signature, e.g. "(int,Counter)", and
 * emits (FUNC, name) and one (FORMAL, parameter) per parameter. */
void end_parameters(void);

/* Called after the body: emits (ENDFUNC, name) and closes the scope. */
void end_function(void);

/* `return expr;` and `return;`. Check the value against the declared
 * return type and emit (RETURN, value). */
void return_value(Expr value, int line);
void return_nothing(int line);

/* ---- Calls ------------------------------------------------------- */

/* Arguments are evaluated left to right, so the grammar pushes each one
 * as soon as it is reduced. The call that follows takes the last `count`
 * of them. arg_discard drops them when no call consumes them. */
void arg_push(Expr argument);
Symbol *lookup_value(const char *name);
bool require_global(Symbol *symbol);
void check_deferred_global(Symbol *symbol, const Symbol *callee, int line);
bool check_field_read(const char *receiver, Symbol *field, int line);
bool check_nested_read(const char *receiver, const MemberPath *path, Symbol *field, int line);
const Quad *instance_of(const char *place);

/* f(args): check the function and the arguments, then emit one (PARAM, arg)
 * per argument followed by (CALL, f, count, result). The result is the
 * function's return type (void gives no operand). */
Expr call_function(const char *name, int count, int line);

/* receiver.name(args): the same for a method of the receiver's class. The
 * receiver is passed as the first (PARAM). */
Expr call_method(Expr receiver, const char *name, int count, int line);

/* ---- Classes ----------------------------------------------------- */

/* `class Name {`: registers the class and opens its member scope.
 * end_class closes it after `}`. */
void begin_class(const char *name, int line);
void end_class(void);

/* After an attribute declaration inside a class: turn the entries that
 * `var_decl` just created into attributes owned by the class. */
void note_attributes(void);

/* `Name(` inside a class: a constructor. Several may exist if their
 * parameters differ. The parameters and body are handled like a function's
 * (declare_parameter, end_parameters, end_function). */
void begin_constructor(const char *name, int line);

/* ---- Objects ----------------------------------------------------- */

/* `new Name(args)`: check the class and pick the constructor that accepts
 * the arguments. Emits (NEW, Name, -, $t) then the constructor call. */
Expr new_object(const char *name, int count, int line);

/* `this`: the current object, only valid inside a class. */
Expr this_expr(int line);

/* receiver.name: look the attribute up in the receiver's class. */
FieldRef resolve_field(Expr receiver, const char *name, int line);

/* Read an attribute: emits (GETFIELD, object, Class.attr, $t). */
Expr field_load(FieldRef field);

/* Use an attribute as an assignment target. Constants are rejected. The
 * store itself is emitted by assign()/update() with emit_field_store. */
Target field_target(FieldRef field, int line);

/* (GETFIELD, object, field, $t) and (SETFIELD, object, field, value).
 * Mostafa's assign() and update() use these for targets with a receiver. */
const char *emit_field_load(const char *object, const char *field);
void emit_field_store(const char *object, const char *field, const char *value);

/* ---- Recovery and cleanup ---------------------------------------- */

/* After a syntax error inside a function or class: close every scope that
 * the discarded text opened and forget the function and class being read.
 * Called when parsing resumes at the top level. */
void classes_recover(void);

/* Free this module's own state. Call before compiler_cleanup(). */
void classes_cleanup(void);

#endif
