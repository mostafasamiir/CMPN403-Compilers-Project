/* Declarations, variables, assignments and expressions (owner: Mostafa).
 * Rules and quadruples are described in docs/types.md. */
#include "semantics.h"
#include "classes.h"
#include "control.h"
#include <float.h>
#include <stdlib.h>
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
const char *symbol_place(const Symbol *s)
{
    for (const Symbol *t = first_symbol(); t && t != s; t = t->next)
        if (strcmp(t->name, s->name) == 0) {
            return save_format("%s#%u", s->name, s->id);
        }
    return s->name;
}

static bool holds_value(SymbolKind kind)
{
    return kind == VARIABLE || kind == CONSTANT || kind == PARAMETER
        || kind == ATTRIBUTE || kind == OBJECT;
}

/* A read of `s` marks it used. Check for-loop updates once the body
 * is available and defer global requirements to the caller. */
static bool note_read(Symbol *s, int line)
{
    s->used = true;
    if (type_is_error(type_of_symbol(s))) return false;
    if (s->kind == CONSTANT && !s->initialized) return false;
    if ((s->kind == VARIABLE || s->kind == OBJECT) && !s->initialized) {
        if (defer_step_read(s, line)) return true;
        if (require_global(s)) return true;
        error_at(line, "%s '%s' is used before being initialized",
                 kind_word(s->kind), s->name);
        return false;
    }
    return true;
}

/* ---- Declarations ----------------------------------------------- */

Type declared_type(const char *name, int line)
{
    Type t = type_named(name);
    if (type_is_error(t)) error_at(line, "unknown type '%s'", name);
    return t;
}

bool declare_variable(const char *name, Type type, bool is_constant,
                      const Expr *init, int line)
{
    SymbolKind kind = is_constant ? CONSTANT
                    : type.kind == TYPE_CLASS ? OBJECT : VARIABLE;
    Symbol *s = insert_symbol(name, kind, type_name(type), line);
    if (!s) {
        error_at(line, "'%s' is already declared in this scope", name);
        return false;
    }
    if (type.kind == TYPE_CLASS) s->class_type = (Symbol *)type.cls;
    if (!init) return true;

    char context[128];
    snprintf(context, sizeof context, "initializer of '%s'", name);
    /* The type check comes first: a void call has no operand but must
     * still be reported when its value is used. */
    if (type_is_error(type) || type_is_error(init->type)
        || !check_assignment(line, type, init->type, context) || !init->place)
        return false;
    const Quad *instance = type.kind == TYPE_CLASS ? instance_of(init->place) : NULL;
    Quad *store = emit("=", convert_to(*init, type).place, NULL, symbol_place(s));
    store->instance = instance;
    s->initialized = true;
    return true;
}

/* ---- Operands --------------------------------------------------- */

Expr literal(TypeKind kind, const char *text) { return (Expr){type_of(kind), text, text}; }
Expr failed_expr(void) { return (Expr){type_error(), NULL, NULL}; }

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
    /* Increase precision only when the short spelling changes the value. */
    for (int digits = 6; digits <= DBL_DECIMAL_DIG; ++digits) {
        snprintf(text, sizeof text, "%.*g", digits, value);
        if (strtod(text, NULL) == value) break;
    }
    if (!strpbrk(text, ".eni")) strcat(text, ".0");
    return literal(TYPE_FLOAT, save_text(text));
}

Expr read_variable(const char *name, int line)
{
    Symbol *s = lookup_value(name);
    if (!s) {
        error_at(line, "undeclared variable '%s'", name);
        return failed_expr();
    }
    if (!holds_value(s->kind)) {
        error_at(line, "'%s' is not a variable", name);
        return failed_expr();
    }
    if (!note_read(s, line)) return failed_expr();
    if (s->kind == ATTRIBUTE && s->class_type) {
        /* A duplicate class has no registered owner. Its diagnostic was emitted on entry. */
        if (!s->owner) return failed_expr();
        FieldRef field = {this_expr(line), s, save_format("%s.%s", s->owner->name, s->name),
                          type_of_symbol(s), line};
        return field_load(field);
    }
    if (!check_field_read(NULL, s, line)) return failed_expr();
    return (Expr){type_of_symbol(s), symbol_place(s), NULL};
}

/* ---- Operators -------------------------------------------------- */

/* Preserve the known value of comparisons and Boolean operators for
 * return-path analysis. The emitted quadruples still use temporaries. */
static const char *known_boolean(const char *op, Expr left, Expr right)
{
    if (!left.literal_text || !right.literal_text) return NULL;
    bool result;
    if (left.type.kind == TYPE_BOOL && right.type.kind == TYPE_BOOL) {
        bool a = strcmp(left.literal_text, "true") == 0;
        bool b = strcmp(right.literal_text, "true") == 0;
        if (strcmp(op, "&&") == 0) result = a && b;
        else if (strcmp(op, "||") == 0) result = a || b;
        else if (strcmp(op, "==") == 0) result = a == b;
        else if (strcmp(op, "!=") == 0) result = a != b;
        else return NULL;
    } else if (type_is_numeric(left.type) && type_is_numeric(right.type)) {
        double a = strtod(left.literal_text, NULL);
        double b = strtod(right.literal_text, NULL);
        if (strcmp(op, "==") == 0) result = a == b;
        else if (strcmp(op, "!=") == 0) result = a != b;
        else if (strcmp(op, "<") == 0) result = a < b;
        else if (strcmp(op, "<=") == 0) result = a <= b;
        else if (strcmp(op, ">") == 0) result = a > b;
        else if (strcmp(op, ">=") == 0) result = a >= b;
        else return NULL;
    } else {
        return NULL;
    }
    return result ? "true" : "false";
}

Expr binary_expr(int line, const char *op, Expr left, Expr right)
{
    Type t = check_binary(line, op, left.type, right.type);
    if (type_is_error(t)) return failed_expr();
    /* Comparisons return bool, so choose the conversion from the operands. */
    if (left.type.kind == TYPE_FLOAT)
        right = convert_to(right, left.type);
    else if (right.type.kind == TYPE_FLOAT)
        left = convert_to(left, right.type);
    const char *temp = new_temp();
    emit(op, left.place, right.place, temp);
    return (Expr){t, temp, t.kind == TYPE_BOOL ? known_boolean(op, left, right) : NULL};
}

Expr unary_expr(int line, const char *op, Expr operand)
{
    Type t = check_unary(line, op, operand.type);
    if (type_is_error(t)) return failed_expr();
    const char *temp = new_temp();
    emit(strcmp(op, "-") == 0 ? "NEG" : "NOT", operand.place, NULL, temp);
    const char *text = NULL;
    if (operand.literal_text && strcmp(op, "-") == 0)
        text = operand.literal_text[0] == '-'
            ? operand.literal_text + 1 : save_format("-%s", operand.literal_text);
    else if (operand.literal_text && strcmp(op, "!") == 0)
        text = strcmp(operand.literal_text, "true") == 0 ? "false" : "true";
    return (Expr){t, temp, text};
}

/* Literals are converted too, as in unoptimized intermediate code
 * (t1 = inttofloat(60) in the lectures); folding them into 60.0 would
 * be an optimization. */
Expr convert_to(Expr value, Type target)
{
    if (target.kind != TYPE_FLOAT || value.type.kind != TYPE_INT || !value.place)
        return value;
    const char *temp = new_temp();
    emit("INTTOFLOAT", value.place, NULL, temp);
    return (Expr){target, temp, value.literal_text};
}

/* ---- Assignments ------------------------------------------------ */

static Target no_target(void) { return (Target){type_error(), NULL, NULL, NULL}; }

Target write_target(const char *name, int line)
{
    Symbol *s = lookup_value(name);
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

/* Store `value` into a target. A field of an object (a target with a
 * receiver) is written with SETFIELD; a variable with a plain assignment. */
static void store_target(Target target, const char *value)
{
    const Quad *instance = target.receiver ? instance_of(target.receiver)
        : target.type.kind == TYPE_CLASS ? instance_of(value) : NULL;
    if (target.receiver) emit_field_store(target.receiver, target.place, value);
    else emit("=", value, NULL, target.place);
    Quad *store = mark_quads().tail;
    store->written = target.symbol;
    store->instance = target.symbol->kind == ATTRIBUTE && !target.receiver ? instance_of("this") : instance;
    store->unknown_receiver = target.receiver && strcmp(target.receiver, "this") && !instance;
}

/* target = target op rhs. A field is loaded first and stored back after. */
static void apply_to_target(Target target, const char *op, const char *rhs)
{
    if (!target.receiver) {
        emit(op, target.place, rhs, target.place);
        return;
    }
    const char *current = emit_field_load(target.receiver, target.place);
    const char *result = new_temp();
    emit(op, current, rhs, result);
    emit_field_store(target.receiver, target.place, result);
}

bool assign(int line, Target target, const char *op, Expr value)
{
    /* The target already failed (a missing variable or field). */
    if (type_is_error(target.type) || !target.symbol) return false;

    char context[128];
    snprintf(context, sizeof context, "assignment to '%s'", target.symbol->name);

    if (strcmp(op, "=") == 0) {
        if (type_is_error(value.type)
            || !check_assignment(line, target.type, value.type, context)
            || !value.place)
            return false;
        store_target(target, convert_to(value, target.type).place);
        target.symbol->initialized = true;
        return true;
    }

    /* x op= e reads x, applies op, and stores the result back. */
    const char operator_text[2] = {op[0], '\0'};
    if (!note_read(target.symbol, line)) return false;
    if (!check_field_read(target.receiver, target.symbol, line)) return false;
    Type result = check_binary(line, operator_text, target.type, value.type);
    if (type_is_error(result) || !check_assignment(line, target.type, result, context))
        return false;
    apply_to_target(target, operator_text, convert_to(value, target.type).place);
    return true;
}

void update(int line, Target target, const char *op)
{
    if (type_is_error(target.type) || !target.symbol) return;
    if (!note_read(target.symbol, line)) return;
    if (!check_field_read(target.receiver, target.symbol, line)) return;
    if (!type_is_numeric(target.type)) {
        error_at(line, "operator '%s' cannot be applied to %s", op, type_name(target.type));
        return;
    }
    /* The 1 is generated here, not written in the source, so a float
     * target gets it as a float directly. */
    apply_to_target(target, op[0] == '+' ? "+" : "-",
                    target.type.kind == TYPE_FLOAT ? "1.0" : "1");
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
