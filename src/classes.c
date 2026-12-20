/* Functions, classes and objects (owner: Ali). See docs/functions_classes.md. */
#include "classes.h"
#include "semantics.h"
#include "control.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- State ------------------------------------------------------ */

/* The class being declared. NULL outside a class and also for a class that
 * was rejected as a duplicate (its body is still read, into a scope that
 * nothing refers to). `in_class` tells these two apart. */
static Symbol *current_class;
static const char *class_name;
static bool in_class;

/* The function, method or constructor whose body is being read. */
static struct {
    bool active;
    bool constructor;
    Symbol *symbol;      /* NULL if it was rejected as a duplicate */
    const char *name;    /* in quadruples: f, Counter.get, Counter.Counter#2 */
    const char *display; /* in messages: f, Counter.get, Counter */
    const Scope *scope;  /* the parameters' scope */
    Type return_type;
    int line;
    bool returned;       /* a return statement was seen */
} fn;

/* Argument values waiting for their call. */
static Expr *arguments;
static size_t argument_count, argument_capacity;

/* ---- Helpers ---------------------------------------------------- */

static void error_at(int line, const char *format, ...)
{
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    semantic_error(line, message);
}

static const char *plural(int n) { return n == 1 ? "" : "s"; }

/* The name used in quadruples: methods and constructors are written with
 * their class, so two classes can share a member name. */
static const char *qualified(const Symbol *s)
{
    if (!s->owner) return s->name;
    char name[192];
    snprintf(name, sizeof name, "%s.%s", s->owner->name, s->name);
    return save_text(name);
}

static const char *kind_text(const Symbol *s)
{
    switch (s->kind) {
    case METHOD:      return "method";
    case CONSTRUCTOR: return "constructor";
    default:          return "function";
    }
}

/* Parameters are the PARAMETER entries of the function's own scope, in
 * declaration order. */
static int param_count(const Symbol *f)
{
    int n = 0;
    if (f->members)
        for (const Symbol *s = first_symbol(); s; s = s->next)
            if (s->scope == f->members && s->kind == PARAMETER) ++n;
    return n;
}

static const Symbol *param_at(const Symbol *f, int index)
{
    int n = 0;
    for (const Symbol *s = first_symbol(); s; s = s->next)
        if (s->scope == f->members && s->kind == PARAMETER && n++ == index)
            return s;
    return NULL;
}

static void build_signature(Symbol *f)
{
    char text[512];
    size_t used = 0;
    text[used++] = '(';
    for (const Symbol *s = first_symbol(); s && used < sizeof text - 2; s = s->next) {
        if (s->scope != f->members || s->kind != PARAMETER) continue;
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s",
                                 text[used - 1] == '(' ? "" : ",", type_name(type_of_symbol(s)));
    }
    if (used > sizeof text - 2) used = sizeof text - 2;
    text[used++] = ')';
    text[used] = '\0';
    f->signature = save_text(text);
}

static void bind_class_type(Symbol *s, Type type)
{
    if (type.kind == TYPE_CLASS) s->class_type = (Symbol *)type.cls;
}

/* ---- Arguments -------------------------------------------------- */

void arg_push(Expr argument)
{
    if (argument_count == argument_capacity) {
        argument_capacity = argument_capacity ? argument_capacity * 2 : 16;
        Expr *grown = realloc(arguments, argument_capacity * sizeof *arguments);
        if (!grown) {
            fputs("Out of memory\n", stderr);
            exit(EXIT_FAILURE);
        }
        arguments = grown;
    }
    arguments[argument_count++] = argument;
}

static void arg_discard(int count)
{
    argument_count -= (size_t)count;
}

/* Does the callee accept these arguments? With `report` set, every wrong
 * argument gets one diagnostic. An argument that already failed is skipped
 * silently, but still makes the call fail. */
static bool arguments_match(const Symbol *f, const char *display, const Expr *args,
                            int count, int line, bool report)
{
    int expected = param_count(f);
    if (count != expected) {
        if (report)
            error_at(line, "%s '%s' expects %d argument%s, got %d",
                     kind_text(f), display, expected, plural(expected), count);
        return false;
    }
    bool ok = true;
    for (int i = 0; i < count; ++i) {
        Type wanted = type_of_symbol(param_at(f, i));
        if (type_is_error(args[i].type) || type_is_error(wanted)) {
            if (type_is_error(args[i].type)) ok = false;
            continue;
        }
        if (report) {
            char context[160];
            snprintf(context, sizeof context, "argument %d of '%s'", i + 1, display);
            if (!check_assignment(line, wanted, args[i].type, context)) ok = false;
        } else if (!type_assignable(wanted, args[i].type)) {
            ok = false;
        }
    }
    return ok;
}

/* Emit the PARAM quadruples and the CALL for a call that passed its
 * checks. `receiver` is the object of a method or constructor call. */
static Expr emit_call(const Symbol *f, const char *receiver, const Expr *args, int count)
{
    int passed = count;
    if (receiver) {
        emit("PARAM", receiver, NULL, NULL);
        ++passed;
    }
    for (int i = 0; i < count; ++i) {
        Expr value = convert_to(args[i], type_of_symbol(param_at(f, i)));
        emit("PARAM", value.place, NULL, NULL);
    }
    Type result = type_of_symbol(f);
    const char *place = NULL;
    if (f->kind != CONSTRUCTOR && result.kind != TYPE_VOID) place = new_temp();
    char passed_text[16];
    snprintf(passed_text, sizeof passed_text, "%d", passed);
    emit("CALL", qualified(f), passed_text, place);
    return (Expr){f->kind == CONSTRUCTOR ? type_of(TYPE_VOID) : result, place, false};
}

/* ---- Functions -------------------------------------------------- */

void begin_function(const char *name, Type return_type, int line)
{
    SymbolKind kind = in_class ? METHOD : FUNCTION_SYMBOL;
    bool typed = return_type.kind != TYPE_VOID;
    Symbol *f = insert_symbol(name, kind, typed ? type_name(return_type) : NULL, line);
    if (!f) {
        if (in_class)
            error_at(line, "method '%s' is already declared in this class", name);
        else
            error_at(line, "function '%s' is already declared in this scope", name);
    } else {
        f->owner = current_class;
        f->initialized = true;
        bind_class_type(f, return_type);
    }
    fn.active = true;
    fn.constructor = false;
    fn.symbol = f;
    fn.line = line;
    fn.returned = false;
    fn.return_type = return_type;
    if (f) {
        fn.name = qualified(f);
    } else if (current_class) {
        char text[192];
        snprintf(text, sizeof text, "%s.%s", current_class->name, name);
        fn.name = save_text(text);
    } else {
        fn.name = name;
    }
    fn.display = fn.name;
    Scope *scope = enter_scope();
    fn.scope = scope;
    if (f) f->members = scope;
}

void begin_constructor(const char *name, int line)
{
    fn.active = true;
    fn.constructor = true;
    fn.symbol = NULL;
    fn.return_type = type_of(TYPE_VOID);
    fn.name = name;
    fn.line = line;
    fn.returned = false;

    Symbol *registered = NULL;
    if (current_class && strcmp(name, current_class->name) != 0) {
        error_at(line, "constructor '%s' must have the name of its class '%s'",
                 name, current_class->name);
    } else if (current_class) {
        /* Constructors are stored as `new`, a keyword, so that the class
         * name stays visible as a type inside the class body. Each further
         * constructor gets a number so that several can share the scope. */
        char unique[32] = "new";
        for (int n = 2; find_in_scope(current_scope(), unique); ++n)
            snprintf(unique, sizeof unique, "new#%d", n);
        registered = insert_symbol(unique, CONSTRUCTOR, NULL, line);
        registered->owner = current_class;
        registered->initialized = true;
        fn.symbol = registered;
    }
    fn.display = name;
    if (registered) fn.name = qualified(registered);
    Scope *scope = enter_scope();
    fn.scope = scope;
    if (registered) registered->members = scope;
}

void declare_parameter(Type type, const char *name, int line)
{
    Symbol *p = insert_symbol(name, PARAMETER, type_name(type), line);
    if (!p) {
        error_at(line, "parameter '%s' is already declared in '%s'", name, fn.display);
        return;
    }
    bind_class_type(p, type);
    p->initialized = true;
}

void end_parameters(void)
{
    if (fn.symbol) {
        build_signature(fn.symbol);
        if (fn.symbol->kind == CONSTRUCTOR)
            for (const Symbol *s = first_symbol(); s && s != fn.symbol; s = s->next)
                if (s->kind == CONSTRUCTOR && s->owner == fn.symbol->owner
                    && strcmp(s->signature, fn.symbol->signature) == 0) {
                    error_at(fn.symbol->line,
                             "constructor '%s' with parameters %s is already declared",
                             fn.display, fn.symbol->signature);
                    break;
                }
    }
    emit("FUNC", fn.name, NULL, NULL);
    for (const Symbol *s = first_symbol(); s; s = s->next)
        if (s->scope == fn.scope && s->kind == PARAMETER)
            emit("FORMAL", symbol_place(s), NULL, NULL);
    /* The body's `{` reuses the parameter scope, so a local named like a
     * parameter is reported as a duplicate. */
    use_scope_for_body();
}

void end_function(void)
{
    /* Only a check that some return exists: which paths reach it is not tracked. */
    if (!fn.constructor && !fn.returned && fn.return_type.kind != TYPE_VOID
        && !type_is_error(fn.return_type))
        error_at(fn.line, "function '%s' has no return statement but must return %s",
                 fn.display, type_name(fn.return_type));
    emit("ENDFUNC", fn.name, NULL, NULL);
    leave_scope();
    fn.active = false;
    fn.symbol = NULL;
}

void return_value(Expr value, int line)
{
    if (!fn.active) {
        error_at(line, "'return' is only allowed inside a function");
        return;
    }
    fn.returned = true;
    if (fn.constructor || fn.return_type.kind == TYPE_VOID) {
        error_at(line, "%s '%s' returns no value, so 'return' cannot have one",
                 fn.constructor ? "constructor" : "function", fn.display);
        return;
    }
    if (type_is_error(fn.return_type) || type_is_error(value.type) || !value.place)
        return;
    char context[160];
    snprintf(context, sizeof context, "return of '%s'", fn.display);
    if (!check_assignment(line, fn.return_type, value.type, context)) return;
    emit("RETURN", convert_to(value, fn.return_type).place, NULL, NULL);
}

void return_nothing(int line)
{
    if (!fn.active) {
        error_at(line, "'return' is only allowed inside a function");
        return;
    }
    fn.returned = true;
    if (!fn.constructor && fn.return_type.kind != TYPE_VOID
        && !type_is_error(fn.return_type)) {
        error_at(line, "function '%s' must return a value of type %s",
                 fn.display, type_name(fn.return_type));
        return;
    }
    emit("RETURN", NULL, NULL, NULL);
}

/* ---- Calls ------------------------------------------------------ */

Expr call_function(const char *name, int count, int line)
{
    const Expr *args = arguments + argument_count - (size_t)count;
    Symbol *f = lookup(name);
    Expr result = unresolved();

    if (!f) {
        error_at(line, "undeclared function '%s'", name);
    } else if (f->kind != FUNCTION_SYMBOL && f->kind != METHOD) {
        error_at(line, "'%s' is not a function", name);
    } else if (arguments_match(f, qualified(f), args, count, line, true)) {
        /* Inside a class, a plain method name calls it on the current object. */
        result = emit_call(f, f->kind == METHOD ? "this" : NULL, args, count);
    }
    arg_discard(count);
    return result;
}

Expr call_method(Expr receiver, const char *name, int count, int line)
{
    const Expr *args = arguments + argument_count - (size_t)count;
    Expr result = unresolved();

    if (type_is_error(receiver.type)) {
        /* Already reported (or still pending): stay silent. */
    } else if (receiver.type.kind != TYPE_CLASS) {
        error_at(line, "cannot call method '%s' on a value of type %s",
                 name, type_name(receiver.type));
    } else {
        Symbol *m = find_in_scope(receiver.type.cls->members, name);
        if (!m || (m->kind != METHOD && m->kind != ATTRIBUTE && m->kind != CONSTANT))
            error_at(line, "class '%s' has no method '%s'", type_name(receiver.type), name);
        else if (m->kind != METHOD)
            error_at(line, "'%s' is an attribute of class '%s', not a method",
                     name, type_name(receiver.type));
        else if (arguments_match(m, qualified(m), args, count, line, true))
            result = emit_call(m, receiver.place, args, count);
    }
    arg_discard(count);
    return result;
}

/* ---- Classes ---------------------------------------------------- */

void begin_class(const char *name, int line)
{
    Symbol *c = insert_symbol(name, CLASS_SYMBOL, NULL, line);
    if (!c) error_at(line, "class '%s' is already declared in this scope", name);
    else c->initialized = true;
    in_class = true;
    current_class = c;
    class_name = save_text(name);
    Scope *scope = enter_scope();
    if (c) c->members = scope;
    emit("CLASS", name, NULL, NULL);
}

void end_class(void)
{
    emit("ENDCLASS", class_name, NULL, NULL);
    leave_scope();
    in_class = false;
    current_class = NULL;
}

void note_attributes(void)
{
    for (Symbol *s = first_symbol(); s; s = s->next) {
        if (s->scope != current_scope() || s->owner) continue;
        if (s->kind != VARIABLE && s->kind != CONSTANT && s->kind != OBJECT) continue;
        s->owner = current_class;
        /* A constant attribute stays a constant so that writes are rejected. */
        if (s->kind == CONSTANT) s->used = true;
        else s->kind = ATTRIBUTE;
    }
}

/* ---- Objects ---------------------------------------------------- */

Expr new_object(const char *name, int count, int line)
{
    const Expr *args = arguments + argument_count - (size_t)count;
    Symbol *c = lookup(name);
    Expr result = unresolved();

    if (!c) {
        error_at(line, "undeclared class '%s'", name);
    } else if (c->kind != CLASS_SYMBOL) {
        error_at(line, "'%s' is not a class", name);
    } else {
        const Symbol *chosen = NULL;
        int constructors = 0;
        bool failed = false;
        for (const Symbol *s = first_symbol(); s; s = s->next)
            if (s->kind == CONSTRUCTOR && s->owner == c) ++constructors;

        if (constructors == 0) {
            if (count > 0) {
                error_at(line, "class '%s' has no constructor, so 'new %s' takes no arguments",
                         name, name);
                failed = true;
            }
        } else if (constructors == 1) {
            for (const Symbol *s = first_symbol(); s && !chosen; s = s->next)
                if (s->kind == CONSTRUCTOR && s->owner == c) chosen = s;
            failed = !arguments_match(chosen, name, args, count, line, true);
        } else {
            for (const Symbol *s = first_symbol(); s && !chosen; s = s->next)
                if (s->kind == CONSTRUCTOR && s->owner == c
                    && arguments_match(s, name, args, count, line, false))
                    chosen = s;
            if (!chosen) {
                /* An argument that already failed was reported earlier. */
                bool earlier = false;
                for (int i = 0; i < count; ++i)
                    if (type_is_error(args[i].type)) earlier = true;
                if (!earlier)
                    error_at(line, "no constructor of class '%s' matches this call with %d argument%s",
                             name, count, plural(count));
                failed = true;
            }
        }

        if (!failed) {
            const char *object = new_temp();
            emit("NEW", name, NULL, object);
            if (chosen) emit_call(chosen, object, args, count);
            result = (Expr){type_of_class(c), object, false};
        }
    }
    arg_discard(count);
    return result;
}

Expr this_expr(int line)
{
    if (!in_class) {
        error_at(line, "'this' can only be used inside a class");
        return unresolved();
    }
    if (!current_class) return unresolved();
    return (Expr){type_of_class(current_class), "this", false};
}

FieldRef resolve_field(Expr receiver, const char *name, int line)
{
    FieldRef ref = {receiver, NULL, NULL, type_error()};

    /* The receiver already failed (and was reported): nothing more to say. */
    if (type_is_error(receiver.type) || !receiver.place) return ref;
    if (receiver.type.kind != TYPE_CLASS) {
        error_at(line, "cannot access member '%s' of a value of type %s",
                 name, type_name(receiver.type));
        return ref;
    }
    const char *cls = type_name(receiver.type);
    Symbol *f = find_in_scope(receiver.type.cls->members, name);
    if (!f || (f->kind != ATTRIBUTE && f->kind != CONSTANT && f->kind != METHOD)) {
        error_at(line, "class '%s' has no attribute '%s'", cls, name);
        return ref;
    }
    if (f->kind == METHOD) {
        error_at(line, "'%s' is a method of class '%s'; call it with ()", name, cls);
        return ref;
    }
    char place[192];
    snprintf(place, sizeof place, "%s.%s", cls, name);
    ref.field = f;
    ref.place = save_text(place);
    ref.type = type_of_symbol(f);
    return ref;
}

Expr field_load(FieldRef field)
{
    if (!field.field) return unresolved();
    return (Expr){field.type, emit_field_load(field.receiver.place, field.place), false};
}

Target field_target(FieldRef field, int line)
{
    if (!field.field) return (Target){type_error(), NULL, NULL, NULL};
    if (field.field->kind == CONSTANT) {
        error_at(line, "cannot assign to constant '%s'", field.field->name);
        return (Target){type_error(), NULL, NULL, NULL};
    }
    return (Target){field.type, field.place, field.receiver.place, field.field};
}

const char *emit_field_load(const char *object, const char *field)
{
    const char *temp = new_temp();
    emit("GETFIELD", object, field, temp);
    return temp;
}

void emit_field_store(const char *object, const char *field, const char *value)
{
    emit("SETFIELD", object, field, value);
}

/* ---- Recovery and cleanup --------------------------------------- */

void classes_recover(void)
{
    while (current_scope()->parent) leave_scope();
    fn.active = false;
    fn.symbol = NULL;
    in_class = false;
    current_class = NULL;
    argument_count = 0;
}

void classes_cleanup(void)
{
    classes_recover();
    free(arguments);
    arguments = NULL;
    argument_capacity = 0;
}
