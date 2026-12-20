/* Shared type module (owner: Mostafa). Rules are in docs/types.md. */
#include "types.h"
#include <string.h>

static const char *const builtin_names[] = {
    [TYPE_ERROR] = "<error>", [TYPE_VOID] = "void", [TYPE_INT] = "int",
    [TYPE_FLOAT] = "float", [TYPE_CHAR] = "char", [TYPE_STRING] = "string",
    [TYPE_BOOL] = "bool",
};

/* ---- Building and naming types ---------------------------------- */

Type type_of(TypeKind kind) { return (Type){kind, NULL}; }
Type type_of_class(const Symbol *cls) { return (Type){TYPE_CLASS, cls}; }
Type type_error(void) { return type_of(TYPE_ERROR); }
bool type_is_error(Type t) { return t.kind == TYPE_ERROR; }
bool type_is_numeric(Type t) { return t.kind == TYPE_INT || t.kind == TYPE_FLOAT; }

bool type_equal(Type a, Type b)
{
    return a.kind == b.kind && (a.kind != TYPE_CLASS || a.cls == b.cls);
}

const char *type_name(Type t)
{
    return t.kind == TYPE_CLASS ? t.cls->name : builtin_names[t.kind];
}

/* Only the five source-level type keywords; void and <error> are not
 * names a program can write. */
static bool builtin_named(const char *name, Type *out)
{
    for (TypeKind k = TYPE_INT; k <= TYPE_BOOL; ++k)
        if (strcmp(name, builtin_names[k]) == 0) {
            *out = type_of(k);
            return true;
        }
    return false;
}

Type type_named(const char *name)
{
    Type t;
    if (builtin_named(name, &t)) return t;
    Symbol *s = lookup(name);
    return s && s->kind == CLASS_SYMBOL ? type_of_class(s) : type_error();
}

Type type_of_symbol(const Symbol *s)
{
    if (s->class_type) return type_of_class(s->class_type);
    /* insert_symbol stores "-" for an omitted return type. */
    if ((s->kind == FUNCTION_SYMBOL || s->kind == METHOD)
        && (!s->type || strcmp(s->type, "-") == 0 || strcmp(s->type, "void") == 0))
        return type_of(TYPE_VOID);
    Type t;
    return s->type && builtin_named(s->type, &t) ? t : type_error();
}

/* ---- Rules ------------------------------------------------------ */

bool type_assignable(Type target, Type value)
{
    if (type_is_error(target) || type_is_error(value)) return true;
    if (target.kind == TYPE_VOID || value.kind == TYPE_VOID) return false;
    return type_equal(target, value)
        || (target.kind == TYPE_FLOAT && value.kind == TYPE_INT);
}

static bool op_is(const char *op, const char *const set[])
{
    for (; *set; ++set)
        if (strcmp(op, *set) == 0) return true;
    return false;
}

Type type_binary(const char *op, Type left, Type right)
{
    static const char *const arithmetic[] = {"+", "-", "*", "/", NULL};
    static const char *const ordering[] = {"<", "<=", ">", ">=", NULL};
    static const char *const equality[] = {"==", "!=", NULL};
    static const char *const logical[] = {"&&", "||", NULL};
    const Type boolean = type_of(TYPE_BOOL);

    if (type_is_error(left) || type_is_error(right)) return type_error();
    bool numeric = type_is_numeric(left) && type_is_numeric(right);

    if (op_is(op, arithmetic) && numeric)
        return left.kind == TYPE_FLOAT || right.kind == TYPE_FLOAT
            ? type_of(TYPE_FLOAT) : type_of(TYPE_INT);
    if (strcmp(op, "%") == 0 && left.kind == TYPE_INT && right.kind == TYPE_INT)
        return type_of(TYPE_INT);
    if (op_is(op, ordering)
        && (numeric || (left.kind == TYPE_CHAR && right.kind == TYPE_CHAR)))
        return boolean;
    if (op_is(op, equality) && left.kind != TYPE_VOID
        && (numeric || type_equal(left, right)))
        return boolean;
    if (op_is(op, logical) && left.kind == TYPE_BOOL && right.kind == TYPE_BOOL)
        return boolean;
    return type_error();
}

Type type_unary(const char *op, Type operand)
{
    if (strcmp(op, "-") == 0 && type_is_numeric(operand)) return operand;
    if (strcmp(op, "!") == 0 && operand.kind == TYPE_BOOL) return operand;
    return type_error();
}

/* ---- Checks ----------------------------------------------------- */

bool check_assignment(int line, Type target, Type value, const char *context)
{
    if (type_assignable(target, value)) return true;
    char message[256];
    snprintf(message, sizeof message, "type mismatch in %s: expected %s, got %s",
             context, type_name(target), type_name(value));
    semantic_error(line, message);
    return false;
}

Type check_binary(int line, const char *op, Type left, Type right)
{
    Type result = type_binary(op, left, right);
    if (type_is_error(result) && !type_is_error(left) && !type_is_error(right)) {
        char message[256];
        snprintf(message, sizeof message, "operator '%s' cannot be applied to %s and %s",
                 op, type_name(left), type_name(right));
        semantic_error(line, message);
    }
    return result;
}

Type check_unary(int line, const char *op, Type operand)
{
    Type result = type_unary(op, operand);
    if (type_is_error(result) && !type_is_error(operand)) {
        char message[256];
        snprintf(message, sizeof message, "operator '%s' cannot be applied to %s",
                 op, type_name(operand));
        semantic_error(line, message);
    }
    return result;
}
