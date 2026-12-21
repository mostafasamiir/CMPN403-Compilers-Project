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
static Symbol **class_unset;
static size_t class_unset_count;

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
    Symbol **unset;
    Symbol **saved_globals;
    size_t unset_count;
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
        for (const Symbol *s = f->prototype ? first_prototype() : first_symbol(); s; s = s->next)
            if (s->scope == f->members && s->kind == PARAMETER) ++n;
    return n;
}

static const Symbol *param_at(const Symbol *f, int index)
{
    int n = 0;
    for (const Symbol *s = f->prototype ? first_prototype() : first_symbol(); s; s = s->next)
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

/* Preserve evaluated arguments before a nested call can change a
 * binding. Literal operands and compiler temporaries are already stable. */
static void preserve_arguments(int count)
{
    for (size_t i = 0; i < argument_count - (size_t)count; ++i) {
        Expr *arg = &arguments[i];
        if (!arg->place || arg->literal_text || arg->place[0] == '$') continue;
        const char *copy = new_temp();
        emit("=", arg->place, NULL, copy);
        arg->place = copy;
    }
}

bool require_global(Symbol *symbol)
{
    if (fn.active && !symbol->scope->parent && !can_fall_through(fn.entry)) return true;
    /* Earlier field initializers run before later fields and the constructor. */
    if (current_class && (!fn.active || fn.constructor) && current_class->initializes)
        for (Symbol **p = current_class->initializes; *p; ++p)
            if (*p == symbol) return true;
    /* An earlier complementary guard can establish the value even
     * when neither conditional alone initializes the binding. */
    if (binding_written(fn.entry, NULL, symbol, false)) {
        symbol->initialized = true;
        return true;
    }
    if (symbol->scope->parent) return false;
    Symbol *owner = fn.active ? fn.symbol : current_class;
    if (!owner) return false;
    add_binding(&owner->requires, symbol);
    return true;
}

static Symbol *live_global(Symbol *s)
{
    Scope *root = current_scope();
    while (root->parent) root = root->parent;
    return s->prototype ? find_in_scope(root, s->name) : s;
}

static bool ready_to_call(const Symbol *f, int line)
{
    if (!f->requires || (fn.active && !can_fall_through(fn.entry))) return true;
    for (Symbol **p = f->requires; *p; ++p) {
        Symbol *s = live_global(*p);
        if (s && f->kind == CONSTRUCTOR && f->owner && f->owner->initializes) {
            bool initialized = false;
            for (Symbol **field = f->owner->initializes; *field; ++field)
                if (*field == s) initialized = true;
            if (initialized) continue;
        }
        if (s && (s->initialized || require_global(s))) continue;
        error_at(line, "call to '%s' requires initialized global '%s'", qualified(f), (*p)->name);
        return false;
    }
    return true;
}

/* Only a unique reaching allocation can receive a definite write. */
const Quad *instance_of(const char *place)
{
    if (!place || !strcmp(place, "this")) return NULL;
    size_t count;
    const Quad **instances = reaching_instances(fn.entry, place, &count);
    const Quad *instance = count == 1 ? instances[0] : NULL;
    free(instances);
    return instance;
}

bool check_field_read(const char *receiver, Symbol *field, int line)
{
    if (field->kind != ATTRIBUTE || field->has_default) return true;
    if (fn.active && !can_fall_through(fn.entry)) return true;
    if (!receiver || !strcmp(receiver, "this")) {
        if (fn.symbol && fn.entry && !binding_written(fn.entry, NULL, field, false)) {
            if (fn.constructor) {
                error_at(line, "attribute 'this.%s' is used before being initialized", field->name);
                return false;
            }
            add_binding(&fn.symbol->reads, field);
        }
        return true;
    }
    size_t count;
    const Quad **instances = reaching_instances(fn.entry, receiver, &count);
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        const Quad *instance = instances[i];
        if (!instance || !instance_field_missing(fn.entry, receiver, instance, field)) continue;
        if (fn.symbol && !strcmp(instance->op, "FORMAL")) {
            add_field_effect(&fn.symbol->parameter_reads, instance->formal_index, field);
            continue;
        }
        error_at(line, "attribute '%s.%s' is used before being initialized", receiver, field->name);
        ok = false;
        break;
    }
    free(instances);
    return ok;
}

static Symbol *live_field(Symbol *field)
{
    if (!field->prototype) return field;
    Scope *root = current_scope();
    while (root->parent) root = root->parent;
    Symbol *cls = find_in_scope(root, field->owner->name);
    Symbol *live = cls ? find_in_scope(cls->members, field->name) : NULL;
    return live ? live : field;
}

static bool parameters_ready(const Symbol *f, const Expr *args, int line)
{
    for (FieldEffect *e = f->parameter_reads; e; e = e->next)
        if (!check_field_read(args[e->parameter].place, live_field(e->field), line)) return false;
    return true;
}

static bool receiver_ready(const Symbol *method, const char *place, int line)
{
    if (!method->reads) return true;
    for (Symbol **p = method->reads; *p; ++p)
        if (!check_field_read(place, live_field(*p), line)) return false;
    return true;
}

static Symbol *forward_function(const Symbol *owner, const char *name)
{
    for (Symbol *s = first_prototype(); s; s = s->next) {
        if (!s->signature || strcmp(s->name, name)) continue;
        if (!owner && s->kind == FUNCTION_SYMBOL) return s;
        if (owner && s->kind == METHOD && s->owner && !strcmp(owner->name, s->owner->name))
            return s;
    }
    return NULL;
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
    preserve_arguments(count);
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
    const Quad *instance = instance_of(receiver);
    Quad *call = emit("CALL", qualified(f), passed_text, place);
    call->instance = instance;
    call->receiver = receiver;
    call->unknown_receiver = receiver && strcmp(receiver, "this") && !instance;
    for (FieldEffect *e = f->parameter_writes; e; e = e->next) {
        const Quad *target = instance_of(args[e->parameter].place);
        const char *place = args[e->parameter].place;
        InstanceWrite *write = malloc(sizeof *write);
        if (!write) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
        *write = (InstanceWrite){target, place, live_field(e->field), call->instance_writes};
        call->instance_writes = write;
    }
    record_call(call, f);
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
    fn.errors_at_entry = semantic_count() + syntax_count();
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
    /* A forward call can precede the assignments visible here. Infer
     * requirements independently of the definition's position. */
    for (Symbol *s = first_symbol(); s; s = s->next)
        if (!s->scope->parent && (s->kind == VARIABLE || s->kind == OBJECT) && s->initialized) {
            add_binding(&fn.saved_globals, s);
            s->initialized = false;
        }
    fn.unset = uninitialized_symbols(true, &fn.unset_count);
    fn.entry = emit("FUNC", fn.name, NULL, NULL);
    int index = 0;
    for (const Symbol *s = first_symbol(); s; s = s->next)
        if (s->scope == fn.scope && s->kind == PARAMETER)
            emit("FORMAL", symbol_place(s), NULL, NULL)->formal_index = index++;
    /* The body's `{` reuses the parameter scope, so a local named like a
     * parameter is reported as a duplicate. */
    use_scope_for_body();
}

/* A definition is not a call. Restore the caller's state and retain
 * only global writes guaranteed on every normal exit from the body. */
static void restore_globals(bool completed)
{
    size_t n = 0;
    if (completed && fn.symbol)
        definite_writes(fn.entry, fn.unset, fn.unset_count, true);
    for (size_t i = 0; i < fn.unset_count; ++i) {
        Symbol *s = fn.unset[i];
        if (completed && fn.symbol && s->initialized)
            fn.unset[n++] = s;
        s->initialized = false;
    }
    if (n) {
        fn.unset[n] = NULL;
        fn.symbol->initializes = fn.unset;
    } else free(fn.unset);
    fn.unset = NULL;
    fn.unset_count = 0;
    if (fn.saved_globals) {
        for (Symbol **p = fn.saved_globals; *p; ++p) (*p)->initialized = true;
        free(fn.saved_globals);
        fn.saved_globals = NULL;
    }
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
    if (fn.symbol && current_class)
        for (Symbol *s = first_symbol(); s; s = s->next)
            if (s->kind == ATTRIBUTE && s->owner == current_class
                && binding_written(fn.entry, NULL, s, true))
                add_binding(&fn.symbol->fields, s);
    if (fn.symbol && fn.entry)
        for (const Quad *q = fn.entry->next; q && !strcmp(q->op, "FORMAL"); q = q->next) {
            const Symbol *param = param_at(fn.symbol, q->formal_index);
            if (!param || !param->class_type) continue;
            for (Symbol *s = first_symbol(); s; s = s->next)
                if (s->kind == ATTRIBUTE && s->owner == param->class_type
                    && binding_written(q, q, s, true))
                    add_field_effect(&fn.symbol->parameter_writes, q->formal_index, s);
        }
    restore_globals(fn.errors_at_entry == semantic_count() + syntax_count());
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
    if (current_class && (!f || !f->scope->parent)) {
        Symbol *method = forward_function(current_class, name);
        if (method) f = method;
    }
    if (!f) f = forward_function(NULL, name);
    Expr result = failed_expr();

    if (!f) {
        error_at(line, "undeclared function '%s'", name);
    } else if (f->kind != FUNCTION_SYMBOL && f->kind != METHOD) {
        error_at(line, "'%s' is not a function", name);
    } else if (arguments_match(f, qualified(f), args, count, line, true) && ready_to_call(f, line)
               && receiver_ready(f, "this", line) && parameters_ready(f, args, line)) {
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
        if (!m) m = forward_function(receiver.type.cls, name);
        if (!m || (m->kind != METHOD && m->kind != ATTRIBUTE && m->kind != CONSTANT))
            error_at(line, "class '%s' has no method '%s'", type_name(receiver.type), name);
        else if (m->kind != METHOD)
            error_at(line, "'%s' is an attribute of class '%s', not a method",
                     name, type_name(receiver.type));
        else if (arguments_match(m, qualified(m), args, count, line, true) && ready_to_call(m, line)
                 && receiver_ready(m, receiver.place, line) && parameters_ready(m, args, line))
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
    class_unset = uninitialized_symbols(true, &class_unset_count);
    /* Signatures use class identity from the emitting pass. */
    if (c)
        for (Symbol *s = first_prototype(); s; s = s->next)
            if (s->class_type && !strcmp(s->class_type->name, name)) s->class_type = c;
    class_name = save_text(name);
    Scope *scope = enter_scope();
    if (c) c->members = scope;
    emit("CLASS", name, NULL, NULL);
}

static void restore_class_globals(void)
{
    for (size_t i = 0; i < class_unset_count; ++i) {
        Symbol *s = class_unset[i];
        if (s->initialized && current_class) add_binding(&current_class->initializes, s);
        s->initialized = false;
    }
}

void end_class(void)
{
    restore_class_globals();
    free(class_unset);
    class_unset = NULL;
    class_unset_count = 0;
    emit("ENDCLASS", class_name, NULL, NULL);
    leave_scope();
    in_class = false;
    current_class = NULL;
}

void note_attributes(void)
{
    restore_class_globals();
    for (Symbol *s = first_symbol(); s; s = s->next) {
        if (s->scope != current_scope() || s->owner) continue;
        if (s->kind != VARIABLE && s->kind != CONSTANT && s->kind != OBJECT) continue;
        s->owner = current_class;
        s->has_default = s->initialized;
        /* A constant attribute stays a constant so that writes are rejected. */
        if (s->kind == CONSTANT) s->used = true;
        else s->kind = ATTRIBUTE;
        /* A forward method's receiver summaries must refer to the
         * same field IDs as assignments in the emitting pass. */
        for (Symbol *f = first_prototype(); f; f = f->next) {
            for (FieldEffect *e = f->parameter_reads; e; e = e->next)
                if (e->field->owner && !strcmp(e->field->owner->name, class_name)
                    && !strcmp(e->field->name, s->name)) e->field = s;
            for (FieldEffect *e = f->parameter_writes; e; e = e->next)
                if (e->field->owner && !strcmp(e->field->owner->name, class_name)
                    && !strcmp(e->field->name, s->name)) e->field = s;
            if (!f->owner || strcmp(f->owner->name, class_name)) continue;
            if (f->reads)
                for (Symbol **p = f->reads; *p; ++p)
                    if (!strcmp((*p)->name, s->name)) *p = s;
            if (f->fields)
                for (Symbol **p = f->fields; *p; ++p)
                    if (!strcmp((*p)->name, s->name)) *p = s;
        }
    }
}

/* ---- Objects ---------------------------------------------------- */

static bool constructor_of(const Symbol *s, const Symbol *c)
{
    return s->kind == CONSTRUCTOR && s->initialized && s->signature && s->owner
        && (s->owner == c || (s->prototype && !strcmp(s->owner->name, c->name)));
}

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
        Symbol *candidates = c == current_class && first_prototype() ? first_prototype() : first_symbol();
        for (const Symbol *s = candidates; s; s = s->next)
            if (constructor_of(s, c))
                ++constructors;

        if (constructors == 0) {
            if (count > 0) {
                error_at(line, "class '%s' has no constructor, so 'new %s' takes no arguments",
                         name, name);
                failed = true;
            }
        } else if (constructors == 1) {
            for (const Symbol *s = candidates; s && !chosen; s = s->next)
                if (constructor_of(s, c))
                    chosen = s;
            failed = !arguments_match(chosen, name, args, count, line, true);
        } else {
            int best = count + 1;
            bool ambiguous = false;
            for (const Symbol *s = candidates; s; s = s->next) {
                if (!constructor_of(s, c)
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

        if (!failed && ready_to_call(c, line) && (!chosen || (ready_to_call(chosen, line) && parameters_ready(chosen, args, line)))) {
            preserve_arguments(count);
            const char *object = new_temp();
            record_call(emit("NEW", name, NULL, object), c);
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
    FieldRef ref = {receiver, NULL, NULL, type_error(), line};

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
    if (!check_field_read(field.receiver.place, field.field, field.line)) return failed_expr();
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
    restore_globals(false);
    restore_class_globals();
    free(class_unset);
    class_unset = NULL;
    class_unset_count = 0;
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
