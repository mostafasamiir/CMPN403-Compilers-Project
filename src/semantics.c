/* Declarations, variables, assignments and expressions (owner: Mostafa).
 * Rules and quadruples are described in docs/types.md. */
#include "semantics.h"
#include <stdarg.h>
#include <string.h>

/* ---- Messages --------------------------------------------------- */

static void error_at(int line, const char *format, ...)
{
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    semantic_error(line, message);
}

/* Warnings are printed but not counted: they do not reject the program. */
static void warning_at(int line, const char *format, ...)
{
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    fprintf(stderr, "line %d: warning: %s\n", line, message);
}

static const char *kind_word(SymbolKind kind)
{
    switch (kind) {
    case CONSTANT: return "constant";
    case OBJECT:   return "object";
    default:       return "variable";
    }
}

/* ---- Symbols ---------------------------------------------------- */

/* The operand used for a symbol in quadruples. The first declaration of
 * a name is written as the name; a later one that shadows it gets its
 * symbol ID as well (x#7), so shadowed names stay distinct. */
static const char *symbol_place(const Symbol *s)
{
    for (const Symbol *t = first_symbol(); t && t != s; t = t->next)
        if (strcmp(t->name, s->name) == 0) {
            char place[96];
            snprintf(place, sizeof place, "%s#%u", s->name, s->id);
            return save_text(place);
        }
    return s->name;
}

static bool holds_value(SymbolKind kind)
{
    return kind == VARIABLE || kind == CONSTANT || kind == PARAMETER
        || kind == ATTRIBUTE || kind == OBJECT;
}

/* A read of `s`: mark it used and require a value for plain variables
 * and objects. Parameters and attributes always have one. Initialization
 * is tracked in source order, not per control-flow path. */
static void note_read(Symbol *s, int line)
{
    s->used = true;
    if ((s->kind == VARIABLE || s->kind == OBJECT) && !s->initialized)
        error_at(line, "%s '%s' is used before being initialized",
                 kind_word(s->kind), s->name);
}

/* ---- Declarations ----------------------------------------------- */

Type declared_type(const char *name, int line)
{
    Type t = type_named(name);
    if (type_is_error(t)) error_at(line, "unknown type '%s'", name);
    return t;
}

void declare_variable(const char *name, Type type, bool is_constant,
                      const Expr *init, int line)
{
    SymbolKind kind = is_constant ? CONSTANT
                    : type.kind == TYPE_CLASS ? OBJECT : VARIABLE;
    Symbol *s = insert_symbol(name, kind, type_name(type), line);
    if (!s) {
        error_at(line, "'%s' is already declared in this scope", name);
        return;
    }
    if (type.kind == TYPE_CLASS) s->class_type = (Symbol *)type.cls;
    if (!init) return;

    s->initialized = true;
    char context[128];
    snprintf(context, sizeof context, "initializer of '%s'", name);
    if (check_assignment(line, type, init->type, context)
        && !type_is_error(type) && init->place)
        emit("=", init->place, NULL, symbol_place(s));
}

/* ---- Operands --------------------------------------------------- */

Expr literal(TypeKind kind, const char *text) { return (Expr){type_of(kind), text}; }
Expr unresolved(void) { return (Expr){type_error(), NULL}; }

Expr int_literal(long value)
{
    char text[32];
    snprintf(text, sizeof text, "%ld", value);
    return literal(TYPE_INT, save_text(text));
}

Expr float_literal(double value)
{
    /* Keep a decimal point so 1.0 is not shown as the integer 1. */
    char text[40];
    snprintf(text, sizeof text, "%g", value);
    if (!strpbrk(text, ".eni")) strcat(text, ".0");
    return literal(TYPE_FLOAT, save_text(text));
}

Expr read_variable(const char *name, int line)
{
    Symbol *s = lookup(name);
    if (!s) {
        error_at(line, "undeclared variable '%s'", name);
        return unresolved();
    }
    if (!holds_value(s->kind)) {
        error_at(line, "'%s' is not a variable", name);
        return unresolved();
    }
    note_read(s, line);
    return (Expr){type_of_symbol(s), symbol_place(s)};
}

/* ---- Operators -------------------------------------------------- */

Expr binary_expr(int line, const char *op, Expr left, Expr right)
{
    Type t = check_binary(line, op, left.type, right.type);
    if (type_is_error(t)) return unresolved();
    const char *temp = new_temp();
    emit(op, left.place, right.place, temp);
    return (Expr){t, temp};
}

Expr unary_expr(int line, const char *op, Expr operand)
{
    Type t = check_unary(line, op, operand.type);
    if (type_is_error(t)) return unresolved();
    const char *temp = new_temp();
    emit(strcmp(op, "-") == 0 ? "NEG" : "NOT", operand.place, NULL, temp);
    return (Expr){t, temp};
}

/* ---- Assignments ------------------------------------------------ */

static Target no_target(void) { return (Target){type_error(), NULL, NULL, NULL}; }

Target write_target(const char *name, int line)
{
    Symbol *s = lookup(name);
    if (!s) {
        error_at(line, "undeclared variable '%s'", name);
        return no_target();
    }
    if (s->kind == CONSTANT) {
        error_at(line, "cannot assign to constant '%s'", name);
        return no_target();
    }
    if (!holds_value(s->kind)) {
        error_at(line, "'%s' is not a variable", name);
        return no_target();
    }
    return (Target){type_of_symbol(s), symbol_place(s), NULL, s};
}

void assign(int line, Target target, const char *op, Expr value)
{
    /* The target already failed, or is a field still to be resolved. */
    if (type_is_error(target.type) || !target.symbol) return;

    char context[128];
    snprintf(context, sizeof context, "assignment to '%s'", target.symbol->name);

    if (strcmp(op, "=") == 0) {
        target.symbol->initialized = true;
        if (check_assignment(line, target.type, value.type, context) && value.place)
            emit("=", value.place, NULL, target.place);
        return;
    }

    /* x op= e reads x, applies op, and stores the result back. */
    const char operator_text[2] = {op[0], '\0'};
    note_read(target.symbol, line);
    Type result = check_binary(line, operator_text, target.type, value.type);
    if (!type_is_error(result) && check_assignment(line, target.type, result, context))
        emit(operator_text, target.place, value.place, target.place);
}

void update(int line, Target target, const char *op)
{
    if (type_is_error(target.type) || !target.symbol) return;
    note_read(target.symbol, line);
    if (!type_is_numeric(target.type)) {
        error_at(line, "operator '%s' cannot be applied to %s", op, type_name(target.type));
        return;
    }
    emit(op[0] == '+' ? "+" : "-", target.place, "1", target.place);
}

/* ---- End of program --------------------------------------------- */

void report_unused(void)
{
    for (const Symbol *s = first_symbol(); s; s = s->next)
        if ((s->kind == VARIABLE || s->kind == CONSTANT || s->kind == OBJECT)
            && !s->used && !type_is_error(type_of_symbol(s)))
            warning_at(s->line, "%s '%s' is declared but never used",
                       kind_word(s->kind), s->name);
}
