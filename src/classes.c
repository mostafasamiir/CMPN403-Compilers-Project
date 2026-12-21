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
    const Quad *entry;   /* FUNC quadruple marks the body's start */
    int errors_at_entry;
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
    return save_format("%s.%s", s->owner->name, s->name);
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
    size_t capacity = 3; /* parentheses and terminator */
    for (const Symbol *s = first_symbol(); s; s = s->next)
        if (s->scope == f->members && s->kind == PARAMETER)
            capacity += strlen(type_name(type_of_symbol(s))) + 1;
    char *text = malloc(capacity);
    if (!text) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    size_t used = 0;
    text[used++] = '(';
    for (const Symbol *s = first_symbol(); s; s = s->next) {
        if (s->scope != f->members || s->kind != PARAMETER) continue;
        used += (size_t)snprintf(text + used, capacity - used, "%s%s",
                                 text[used - 1] == '(' ? "" : ",", type_name(type_of_symbol(s)));
    }
    text[used++] = ')';
    text[used] = '\0';
    f->signature = save_text(text);
    free(text);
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
            ok = false;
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
    return (Expr){f->kind == CONSTRUCTOR ? type_of(TYPE_VOID) : result, place, NULL};
}

/* ---- Functions -------------------------------------------------- */

void begin_function(const char *name, Type return_type, int line)
{
    fn.errors_at_entry = semantic_count() + syntax_count();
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
                    fn.symbol->initialized = false;
                    break;
                }
    }
    fn.entry = emit("FUNC", fn.name, NULL, NULL);
    for (const Symbol *s = first_symbol(); s; s = s->next)
        if (s->scope == fn.scope && s->kind == PARAMETER)
            emit("FORMAL", symbol_place(s), NULL, NULL);
    /* The body's `{` reuses the parameter scope, so a local named like a
     * parameter is reported as a duplicate. */
    use_scope_for_body();
}

/* Follow control-flow edges within the current function. The index just
 * past its last instruction represents falling through without a return.
 * Unknown conditions follow both edges, while known bools take one. */
static size_t label_index(const Quad *const *code, size_t count, const char *name)
{
    for (size_t i = 0; i < count; ++i)
        if (strcmp(code[i]->op, "LABEL") == 0 && strcmp(code[i]->result, name) == 0)
            return i;
    return count;
}

static bool can_fall_through(const Quad *entry)
{
    size_t count = 0;
    for (const Quad *q = entry->next; q; q = q->next) ++count;
    const Quad **code = calloc(count + 1, sizeof *code);
    bool *visited = calloc(count + 1, sizeof *visited);
    size_t *pending = calloc(count + 1, sizeof *pending);
    if (!code || !visited || !pending) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    size_t i = 0;
    for (const Quad *q = entry->next; q; q = q->next) code[i++] = q;
    size_t size = 1;
    pending[0] = 0;
    visited[0] = true;
    while (size) {
        i = pending[--size];
        if (i == count) break;
        const Quad *q = code[i];
        if (strcmp(q->op, "RETURN") == 0) continue;
        bool jump = strcmp(q->op, "JMP") == 0;
        bool conditional = strcmp(q->op, "JF") == 0;
        bool take_branch = jump || (conditional && q->branch_truth != 1);
        bool take_next = !jump && (!conditional || q->branch_truth != -1);
        if (take_branch) {
            size_t target = label_index(code, count, q->result);
            if (!visited[target]) {
                visited[target] = true;
                pending[size++] = target;
            }
        }
        if (take_next && !visited[i + 1]) {
            visited[i + 1] = true;
            pending[size++] = i + 1;
        }
    }
    bool falls = visited[count];
    free(pending);
    free(visited);
    free(code);
    return falls;
}

void end_function(void)
{
    if (!fn.constructor && fn.return_type.kind != TYPE_VOID
        && !type_is_error(fn.return_type)
        && fn.errors_at_entry == semantic_count() + syntax_count()
        && can_fall_through(fn.entry)) {
        if (fn.returned)
            error_at(fn.line, "function '%s' can finish without returning %s",
                     fn.display, type_name(fn.return_type));
        else
            error_at(fn.line, "function '%s' has no return statement but must return %s",
                     fn.display, type_name(fn.return_type));
    }
    emit("ENDFUNC", fn.name, NULL, NULL);
    leave_scope();
    fn.active = false;
    fn.symbol = NULL;
    fn.entry = NULL;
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
    if (type_is_error(fn.return_type) || type_is_error(value.type))
        return;
    char context[160];
    snprintf(context, sizeof context, "return of '%s'", fn.display);
    if (!check_assignment(line, fn.return_type, value.type, context) || !value.place)
        return;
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
    const Expr *args = count ? arguments + argument_count - (size_t)count : NULL;
    Symbol *f = lookup(name);
    Expr result = failed_expr();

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
    const Expr *args = count ? arguments + argument_count - (size_t)count : NULL;
    Expr result = failed_expr();

    if (type_is_error(receiver.type)) {
        /* Already reported: stay silent. */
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
    const Expr *args = count ? arguments + argument_count - (size_t)count : NULL;
    Symbol *c = lookup(name);
    Expr result = failed_expr();

    if (!c) {
        error_at(line, "undeclared class '%s'", name);
    } else if (c->kind != CLASS_SYMBOL) {
        error_at(line, "'%s' is not a class", name);
    } else {
        const Symbol *chosen = NULL;
        int constructors = 0;
        bool failed = false;
        for (const Symbol *s = first_symbol(); s; s = s->next)
            if (s->kind == CONSTRUCTOR && s->owner == c && s->initialized)
                ++constructors;

        if (constructors == 0) {
            if (count > 0) {
                error_at(line, "class '%s' has no constructor, so 'new %s' takes no arguments",
                         name, name);
                failed = true;
            }
        } else if (constructors == 1) {
            for (const Symbol *s = first_symbol(); s && !chosen; s = s->next)
                if (s->kind == CONSTRUCTOR && s->owner == c && s->initialized)
                    chosen = s;
            failed = !arguments_match(chosen, name, args, count, line, true);
        } else {
            int best = count + 1;
            bool ambiguous = false;
            for (const Symbol *s = first_symbol(); s; s = s->next) {
                if (s->kind != CONSTRUCTOR || s->owner != c || !s->initialized
                    || !arguments_match(s, name, args, count, line, false))
                    continue;
                int conversions = 0;
                for (int i = 0; i < count; ++i)
                    if (!type_equal(type_of_symbol(param_at(s, i)), args[i].type))
                        ++conversions;
                if (conversions < best) {
                    chosen = s;
                    best = conversions;
                    ambiguous = false;
                } else if (conversions == best) {
                    ambiguous = true;
                }
            }
            if (!chosen) {
                /* An argument that already failed was reported earlier. */
                bool earlier = false;
                for (int i = 0; i < count; ++i)
                    if (type_is_error(args[i].type)) earlier = true;
                if (!earlier)
                    error_at(line, "no constructor of class '%s' matches this call with %d argument%s",
                             name, count, plural(count));
                failed = true;
            } else if (ambiguous) {
                error_at(line, "ambiguous constructor call for class '%s' with %d argument%s",
                         name, count, plural(count));
                failed = true;
            }
        }

        if (!failed) {
            const char *object = new_temp();
            emit("NEW", name, NULL, object);
            if (chosen) emit_call(chosen, object, args, count);
            result = (Expr){type_of_class(c), object, NULL};
        }
    }
    arg_discard(count);
    return result;
}

Expr this_expr(int line)
{
    if (!in_class) {
        error_at(line, "'this' can only be used inside a class");
        return failed_expr();
    }
    if (!current_class) return failed_expr();
    return (Expr){type_of_class(current_class), "this", NULL};
}

FieldRef resolve_field(Expr receiver, const char *name, int line)
{
    FieldRef ref = {receiver, NULL, NULL, type_error()};

    /* The receiver already failed (and was reported): nothing more to say. */
    if (type_is_error(receiver.type)) return ref;
    if (receiver.type.kind != TYPE_CLASS) {
        error_at(line, "cannot access member '%s' of a value of type %s",
                 name, type_name(receiver.type));
        return ref;
    }
    if (!receiver.place) return ref;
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
    ref.field = f;
    ref.place = qualified(f);
    ref.type = type_of_symbol(f);
    return ref;
}

Expr field_load(FieldRef field)
{
    if (!field.field || type_is_error(field.type)) return failed_expr();
    field.field->used = true;
    return (Expr){field.type, emit_field_load(field.receiver.place, field.place), NULL};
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
    fn.entry = NULL;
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
