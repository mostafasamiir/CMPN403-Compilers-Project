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
static const Quad *class_entry;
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
    if ((fn.active || !current_class) && !symbol->scope->parent && !can_fall_through(fn.entry)) return true;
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

const Quad *global_object_origin(const char *place)
{
    for (Symbol *s = first_symbol(); s; s = s->next) {
        if (s->scope->parent || s->kind != OBJECT || strcmp(symbol_place(s), place)) continue;
        if (!s->object_origin) {
            s->object_origin = calloc(1, sizeof *s->object_origin);
            if (!s->object_origin) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
            s->object_origin->op = "GLOBAL";
            s->object_origin->written = s;
        }
        return s->object_origin;
    }
    return NULL;
}

static bool ready_to_call(const Symbol *f, int line)
{
    if (!f->requires) return true;
    for (Symbol **p = f->requires; *p; ++p) {
        Symbol *s = live_global(*p);
        if (s && f->kind == CONSTRUCTOR && f->owner && f->owner->initializes) {
            bool initialized = false;
            for (Symbol **field = f->owner->initializes; *field; ++field)
                if (*field == s) initialized = true;
            if (initialized) continue;
        }
        if (s && (s->initialized || defer_step_global(s, f, line) || require_global(s))) continue;
        error_at(line, "call to '%s' requires initialized global '%s'", qualified(f), (*p)->name);
        return false;
    }
    return true;
}

void check_deferred_global(Symbol *symbol, const Symbol *callee, int line)
{
    if (!can_fall_through(fn.entry)) return;
    /* The deferred binding was unset at the textual update. The graph
     * now includes the body and all paths that reach the update. */
    if (binding_written(fn.entry, NULL, symbol, false)) return;
    if (!symbol->scope->parent && fn.symbol) {
        add_binding(&fn.symbol->requires, symbol);
        return;
    }
    if (callee)
        error_at(line, "call to '%s' requires initialized global '%s'", qualified(callee), symbol->name);
    else
        error_at(line, "%s '%s' is used before being initialized",
                 symbol->kind == OBJECT ? "object" : "variable", symbol->name);
}

static const Quad *object_entry(void)
{
    return fn.entry ? fn.entry : class_entry;
}

/* Only a unique reaching allocation can receive a definite write. */
const Quad *instance_of(const char *place)
{
    if (!place) return NULL;
    if (!strcmp(place, "this")) return object_entry();
    size_t count;
    const Quad **instances = reaching_instances(object_entry(), place, &count);
    const Quad *instance = count == 1 ? instances[0] : NULL;
    free(instances);
    return instance;
}

static void record_parameter_read(const Quad *instance, Symbol *field, const int *extra_writers)
{
    int count = param_count(fn.symbol);
    int *writers = malloc(((size_t)count + 1) * sizeof *writers);
    if (!writers) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
    size_t n = 0;
    for (const Quad *q = fn.entry->next; q && !strcmp(q->op, "FORMAL"); q = q->next) {
        if (q == instance) continue;
        const Symbol *param = param_at(fn.symbol, q->formal_index);
        if (!param || param->class_type != field->owner) continue;
        bool written = binding_written(fn.entry, q, field, false);
        if (extra_writers)
            for (const int *p = extra_writers; *p >= 0; ++p)
                if (*p == q->formal_index) written = true;
        if (written) writers[n++] = q->formal_index;
    }
    writers[n] = -1;
    add_parameter_read(&fn.symbol->parameter_reads, instance->formal_index, field, writers);
    free(writers);
}

static const Quad *member_base(const Quad *origin, const MemberPath **path)
{
    *path = NULL;
    while (origin && !strcmp(origin->op, "MEMBER")) {
        *path = member_path(origin->written, *path);
        origin = origin->instance;
    }
    return origin;
}

static bool nested_effect(FieldEffect **effects, const Quad *origin, Symbol *field)
{
    const MemberPath *path;
    const Quad *parent = member_base(origin, &path);
    if (!parent || !path) return false;
    int parameter = -2; /* implicit receiver */
    Symbol *global = NULL;
    if (!strcmp(parent->op, "FORMAL")) parameter = parent->formal_index;
    else if (!strcmp(parent->op, "GLOBAL")) {
        parameter = -1;
        global = parent->written;
    } else if (parent != fn.entry) return false;
    add_nested_field_effect(effects, parameter, global, path, field);
    return true;
}

static bool check_field_read_with_aliases(const char *receiver, Symbol *field, int line, const int *extra_writers)
{
    if (field->kind != ATTRIBUTE) return true;
    bool implicit_receiver = !receiver || !strcmp(receiver, "this");
    /* Methods may run during field initialization, before declarations
     * that normally provide default values have executed. Preserve their
     * receiver requirements even for fields with defaults. */
    bool inspect_default = current_class && !fn.constructor
        && (fn.active || implicit_receiver);
    if (field->has_default && !inspect_default) return true;
    if (defer_step_field(receiver, field, line)) return true;
    if (fn.active && !can_fall_through(fn.entry)) return true;
    if (implicit_receiver) {
        if (!fn.active && field->has_default && !field->prototype) return true;
        const Quad *entry = object_entry();
        if (entry && !binding_written(entry, entry, field, false)) {
            if (fn.constructor || !fn.active) {
                error_at(line, "attribute 'this.%s' is used before being initialized", field->name);
                return false;
            }
            if (fn.symbol) add_binding(&fn.symbol->reads, field);
        }
        return true;
    }
    size_t count;
    const Quad **instances = reaching_instances(object_entry(), receiver, &count);
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        const Quad *instance = instances[i];
        if (!instance || instance->pending_object_result
            || (field->has_default && instance != object_entry())
            || !instance_field_missing(object_entry(), receiver, instance, field)) continue;
        if (!strcmp(instance->op, "MEMBER")) {
            Symbol *owner = fn.symbol ? fn.symbol : current_class;
            if (owner && nested_effect(&owner->parameter_reads, instance, field)) continue;
        }
        if (instance == object_entry()) {
            if (fn.constructor || !fn.active) {
                error_at(line, "attribute '%s.%s' is used before being initialized", receiver, field->name);
                ok = false;
                break;
            }
            if (fn.symbol) add_binding(&fn.symbol->reads, field);
            continue;
        }
        if ((fn.symbol || current_class) && !strcmp(instance->op, "GLOBAL")) {
            Symbol *owner = fn.symbol ? fn.symbol : current_class;
            add_global_field_effect(&owner->parameter_reads, instance->written, field);
            continue;
        }
        if (fn.symbol && !strcmp(instance->op, "FORMAL")) {
            record_parameter_read(instance, field, extra_writers);
            continue;
        }
        error_at(line, "attribute '%s.%s' is used before being initialized", receiver, field->name);
        ok = false;
        break;
    }
    free(instances);
    return ok;
}

bool check_field_read(const char *receiver, Symbol *field, int line)
{
    return check_field_read_with_aliases(receiver, field, line, NULL);
}

static Symbol *live_field(Symbol *field)
{
    if (!field->prototype || !field->owner) return field;
    Scope *root = current_scope();
    while (root->parent) root = root->parent;
    Symbol *cls = find_in_scope(root, field->owner->name);
    Symbol *live = cls ? find_in_scope(cls->members, field->name) : NULL;
    return live ? live : field;
}

static const char *effect_receiver(const FieldEffect *e, const char *receiver, const Expr *args)
{
    if (e->global) {
        Symbol *global = live_global(e->global);
        return global ? symbol_place(global) : NULL;
    }
    return e->parameter == -2 ? receiver : args[e->parameter].place;
}

static const MemberPath *live_path(const MemberPath *path)
{
    if (!path || !path->member) return path;
    return member_path(live_field(path->member), live_path(path->next));
}

static bool check_path_leaf(const char *receiver, const MemberPath *path, Symbol *field, int line)
{
    size_t count;
    const Quad **instances = reaching_path_instances(object_entry(), receiver, path, &count);
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        const Quad *origin = instances[i];
        if (!origin || !path_field_missing(object_entry(), receiver, path, origin, field)) continue;
        Symbol *owner = fn.symbol ? fn.symbol : current_class;
        if (!strcmp(origin->op, "MEMBER") && owner && nested_effect(&owner->parameter_reads, origin, field)) continue;
        const char *display = receiver;
        for (const MemberPath *part = path; part && part->member; part = part->next)
            display = save_format("%s.%s", display, part->member->name);
        error_at(line, "attribute '%s.%s' is used before being initialized", display, field->name);
        ok = false;
        break;
    }
    free(instances);
    return ok;
}

bool check_nested_read(const char *receiver, const MemberPath *path, Symbol *field, int line)
{
    if (defer_step_nested(receiver, path, field, line)) return true;
    if (!receiver || !path || !path->member) return true;
    if (!check_field_read(receiver, path->member, line)) return false;
    const MemberPath *prefix = member_path(path->member, NULL);
    for (const MemberPath *part = path->next; part && part->member; part = part->next) {
        if (!part->member->has_default && !check_path_leaf(receiver, prefix, part->member, line))
            return false;
        prefix = join_member_paths(prefix, member_path(part->member, NULL));
    }
    return check_path_leaf(receiver, prefix, field, line);
}

static bool parameters_ready(const Symbol *f, const char *receiver, const Expr *args, int line)
{
    for (FieldEffect *e = f->parameter_reads; e; e = e->next) {
        const char *place = effect_receiver(e, receiver, args);
        if (!place) continue;
        if (e->path) {
            if (!check_nested_read(place, live_path(e->path), live_field(e->field), line)) return false;
            continue;
        }
        const Quad *instance = instance_of(place);
        bool satisfied = false;
        int *extra = NULL;
        size_t n = 0;
        if (e->prior_writers) {
            size_t count = 0;
            while (e->prior_writers[count] >= 0) ++count;
            extra = malloc((count + 1) * sizeof *extra);
            if (!extra) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
            for (const int *p = e->prior_writers; *p >= 0; ++p) {
                const char *writer = args[*p].place;
                const Quad *target = instance_of(writer);
                if ((instance && instance == target) || definite_alias(object_entry(), writer, place)) {
                    satisfied = true;
                    break;
                }
                if (fn.symbol && target && !strcmp(target->op, "FORMAL"))
                    extra[n++] = target->formal_index;
            }
            extra[n] = -1;
        }
        if (!satisfied)
            satisfied = check_field_read_with_aliases(place, live_field(e->field), line, extra);
        free(extra);
        if (!satisfied) return false;
    }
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
static Symbol *prototype_class(const Symbol *cls)
{
    if (!cls) return NULL;
    for (Symbol *s = first_prototype(); s; s = s->next)
        if (s->kind == CLASS_SYMBOL && !strcmp(s->name, cls->name)) return s;
    return NULL;
}

static Symbol *forward_attribute(const Symbol *cls, const char *name)
{
    Symbol *prior = prototype_class(cls);
    if (prior)
        for (Symbol *s = first_prototype(); s; s = s->next)
            if (s->scope == prior->members && !strcmp(s->name, name)
                && (s->kind == ATTRIBUTE || s->kind == CONSTANT)) return s;
    return NULL;
}

Symbol *lookup_value(const char *name)
{
    Symbol *s = lookup(name);
    /* A later member is visible in method and constructor bodies, but
     * field initializers still run in declaration order. Local bindings
     * and parameters retain their normal shadowing rules. */
    if (fn.active && current_class && (!s || !s->scope->parent)) {
        Symbol *field = forward_attribute(current_class, name);
        if (field) return field;
    }
    return s;
}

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

static void add_instance_write(Quad *call, const Quad *instance, const char *place, Symbol *field)
{
    InstanceWrite *write = malloc(sizeof *write);
    if (!write) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
    *write = (InstanceWrite){instance, place, field, call->instance_writes};
    call->instance_writes = write;
}

static const char *value_alias(const ObjectValue *value, const char *receiver, const Expr *args)
{
    if (value->origin == ORIGIN_THIS) return receiver;
    if (value->origin == ORIGIN_PARAMETER) return args[value->parameter].place;
    if (value->origin == ORIGIN_GLOBAL) {
        Symbol *global = live_global(value->global);
        return global ? symbol_place(global) : NULL;
    }
    return NULL;
}

static void record_object_values(Quad *call, const char *place, Symbol *member, const MemberPath *prefix, const ObjectValue *value,
                                 const char *receiver, const Expr *args)
{
    if (!place) return;
    for (; value && value->present; value = value->next) {
        ObjectTransfer *write = calloc(1, sizeof *write);
        if (!write) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
        write->place = place;
        write->member = member;
        write->destination_prefix = live_path(prefix);
        write->alias = value_alias(value, receiver, args);
        write->source_path = live_path(value->source_path);
        if (!write->alias && value->origin == ORIGIN_NEW) {
            write->source_allocation = value->allocation;
            for (ObjectTransfer *other = call->object_transfers; other; other = other->next)
                if (value->allocation && other->source_allocation == value->allocation && other->origin) {
                    write->origin = other->origin;
                    break;
                }
            if (!write->origin) {
                write->origin = calloc(1, sizeof *write->origin);
                if (!write->origin) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
                write->origin->op = "NEW";
                write->origin->allocation = new_allocation_id();
                write->owns_origin = true;
            }
        }
        if (value->fields)
            for (Symbol **p = value->fields; *p; ++p)
                add_binding(&write->fields, live_field(*p));
        write->next = call->object_transfers;
        call->object_transfers = write;
    }
}

static void record_object_effects(Quad *call, const Symbol *f, const char *receiver,
                                  const Expr *args)
{
    for (FieldEffect *e = f->parameter_writes; e; e = e->next) {
        const char *target = effect_receiver(e, receiver, args);
        if (!target) continue;
        if (e->path) {
            size_t count;
            const Quad **origins = reaching_path_instances(object_entry(), target, live_path(e->path), &count);
            if (count == 1 && origins[0]) add_instance_write(call, origins[0], NULL, live_field(e->field));
            free(origins);
        } else add_instance_write(call, instance_of(target), target, live_field(e->field));
    }
    record_object_values(call, call->result, NULL, NULL, &f->returned, receiver, args);
    for (MemberValue *v = f->member_values; v; v = v->next) {
        const char *target = receiver;
        if (v->global) {
            Symbol *global = live_global(v->global);
            target = global ? symbol_place(global) : NULL;
        } else if (v->parameter >= 0) target = args[v->parameter].place;
        record_object_values(call, target, live_field(v->member), v->prefix, &v->value, receiver, args);
    }
    for (GlobalValue *v = f->global_values; v; v = v->next) {
        Symbol *global = live_global(v->global);
        if (global) record_object_values(call, symbol_place(global), NULL, NULL, &v->value, receiver, args);
    }
}

/* Emit the PARAM quadruples and the CALL for a call that passed its
 * checks. `receiver` is the object of a method or constructor call. */
static Expr emit_call(const Symbol *f, const char *receiver, const Expr *args, int count)
{
    preserve_switch_selector();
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
    call->pending_object_result = collecting && result.kind == TYPE_CLASS && !f->returned.present;
    call->receiver = receiver;
    call->unknown_receiver = receiver && strcmp(receiver, "this") && !instance;
    record_object_effects(call, f, receiver, args);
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

/* Collect the object identity and fields established on a normal path.
 * Multiple return/exit paths retain only information common to them. */
static void merge_value(ObjectValue *value, const ObjectValue *other)
{
    for (; other && other->present; other = other->next) {
        ObjectValue *part = value;
        while (part->present && (part->origin != other->origin
               || part->parameter != other->parameter || part->global != other->global
               || part->source_path != other->source_path)) {
            if (!part->next) {
                part->next = calloc(1, sizeof *part->next);
                if (!part->next) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
            }
            part = part->next;
        }
        if (!part->present) {
            *part = *other;
            part->fields = NULL;
            part->next = NULL;
            if (other->fields)
                for (Symbol **p = other->fields; *p; ++p) add_binding(&part->fields, *p);
        } else {
            if (part->allocation != other->allocation) part->allocation = 0;
            if (!part->fields) continue;
            size_t n = 0;
            for (Symbol **p = part->fields; *p; ++p) {
                bool common = false;
                if (other->fields)
                    for (Symbol **q = other->fields; *q; ++q) if (*p == *q) common = true;
                if (common) part->fields[n++] = *p;
            }
            part->fields[n] = NULL;
        }
    }
}

static ObjectValue describe_value(const char *place, const Symbol *cls, const MemberPath *path)
{
    ObjectValue value = {0};
    size_t count;
    const Quad **instances = reaching_path_instances(object_entry(), place, path, &count);
    for (size_t i = 0; i < count; ++i) {
        const Quad *instance = instances[i];
        if (instance && instance->pending_object_result) continue;
        ObjectValue part = {0};
        part.present = true;
        if (instance) {
            const Quad *base = member_base(instance, &part.source_path);
            if (base == object_entry()) part.origin = ORIGIN_THIS;
            else if (base && !strcmp(base->op, "GLOBAL")) {
                part.origin = ORIGIN_GLOBAL;
                part.global = base->written;
            } else if (base && !strcmp(base->op, "FORMAL")) {
                part.origin = ORIGIN_PARAMETER;
                part.parameter = base->formal_index;
            } else if (!part.source_path) {
                part.origin = ORIGIN_NEW;
                part.allocation = instance->allocation;
            } else part.source_path = NULL;
            for (Symbol *s = first_symbol(); s; s = s->next)
                if (s->kind == ATTRIBUTE && s->owner == cls
                    && (s->has_default || !path_field_missing(object_entry(), place, path, instance, s)))
                    add_binding(&part.fields, s);
        }
        merge_value(&value, &part);
        free_object_value(&part);
    }
    free(instances);
    return value;
}

static ObjectValue describe_object(const char *place, const Symbol *cls)
{
    return describe_value(place, cls, NULL);
}

static void summarize_member_value(const Quad *root, const MemberPath *prefix, Symbol *member)
{
    if (!root || !member->class_type) return;
    const char *place;
    int parameter = -2;
    Symbol *global = NULL;
    if (root == fn.entry) place = "this";
    else if (!strcmp(root->op, "FORMAL")) {
        parameter = root->formal_index;
        place = root->arg1;
    } else if (!strcmp(root->op, "GLOBAL")) {
        parameter = -1;
        global = root->written;
        place = symbol_place(global);
    } else return;
    const MemberPath *path = join_member_paths(prefix, member_path(member, NULL));
    if (!path || !path->member) return;
    ObjectValue value = describe_value(place, member->class_type, path);
    const Quad *previous = fn.entry;
    for (const Quad *q = fn.entry->next; q; previous = q, q = q->next) {
        if (strcmp(q->op, "RETURN")) continue;
        analysis_point = previous;
        ObjectValue returned = describe_value(place, member->class_type, path);
        if (returned.present) merge_value(&value, &returned);
        free_object_value(&returned);
        analysis_point = NULL;
    }
    if (value.present) {
        MemberValue *v = malloc(sizeof *v);
        if (!v) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
        *v = (MemberValue){member, parameter, global, prefix, value, fn.symbol->member_values};
        fn.symbol->member_values = v;
    } else free_object_value(&value);
}

static void summarize_nested_writes(const Quad *parent)
{
    if (!parent) return;
    for (NestedOrigin *n = parent->nested_origins; n; n = n->next) {
        for (Symbol *field = first_symbol(); field; field = field->next)
            if (field->kind == ATTRIBUTE && field->owner == n->member->class_type
                && binding_written(fn.entry, n->origin, field, true)) {
                nested_effect(&fn.symbol->parameter_writes, n->origin, field);
                const MemberPath *prefix;
                const Quad *root = member_base(n->origin, &prefix);
                summarize_member_value(root, prefix, field);
            }
        summarize_nested_writes(n->origin);
    }
}

static void summarize_member_objects(void)
{
    if (!fn.symbol || !current_class) return;
    for (Symbol **p = fn.symbol->fields; p && *p; ++p)
        summarize_member_value(fn.entry, NULL, *p);
}

static void summarize_global_objects(Symbol *owner, const Quad *entry)
{
    for (Symbol *s = first_symbol(); s; s = s->next) {
        if (s->scope->parent || s->kind != OBJECT) continue;
        const char *place = symbol_place(s);
        const Quad *origin = global_object_origin(place);
        for (Symbol *field = first_symbol(); field; field = field->next)
            if (field->kind == ATTRIBUTE && field->owner == s->class_type
                && binding_written(entry, origin, field, true)) {
                add_global_field_effect(&owner->parameter_writes, s, field);
                if (fn.symbol && fn.entry) summarize_member_value(origin, NULL, field);
            }
        ObjectValue summary = describe_object(place, s->class_type);
        const Quad *previous = entry;
        for (const Quad *q = fn.active ? entry->next : NULL; q; previous = q, q = q->next) {
            if (strcmp(q->op, "RETURN")) continue;
            analysis_point = previous;
            ObjectValue returned = describe_object(place, s->class_type);
            if (returned.present) merge_value(&summary, &returned);
            free_object_value(&returned);
            analysis_point = NULL;
        }
        if (summary.present && (summary.next || summary.origin != ORIGIN_GLOBAL || summary.global != s || summary.source_path)) {
            GlobalValue *v = malloc(sizeof *v);
            if (!v) { fputs("Out of memory\n", stderr); exit(EXIT_FAILURE); }
            *v = (GlobalValue){s, summary, owner->global_values};
            owner->global_values = v;
        } else free_object_value(&summary);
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
    if (fn.symbol && current_class) {
        for (Symbol *s = first_symbol(); s; s = s->next)
            if (s->kind == ATTRIBUTE && s->owner == current_class
                && binding_written(fn.entry, fn.entry, s, true))
                add_binding(&fn.symbol->fields, s);
        Symbol *prior = prototype_class(current_class);
        if (prior)
            for (Symbol *s = first_prototype(); s; s = s->next)
                if (s->kind == ATTRIBUTE && s->owner == prior
                    && !find_in_scope(current_class->members, s->name)
                    && binding_written(fn.entry, fn.entry, s, true))
                    add_binding(&fn.symbol->fields, s);
    }
    if (fn.symbol && fn.entry)
        for (const Quad *q = fn.entry->next; q && !strcmp(q->op, "FORMAL"); q = q->next) {
            const Symbol *param = param_at(fn.symbol, q->formal_index);
            if (!param || !param->class_type) continue;
            for (Symbol *s = first_symbol(); s; s = s->next)
                if (s->kind == ATTRIBUTE && s->owner == param->class_type
                    && binding_written(q, q, s, true)) {
                    add_field_effect(&fn.symbol->parameter_writes, q->formal_index, s);
                    summarize_member_value(q, NULL, s);
                }
        }
    if (fn.symbol && fn.entry) {
        summarize_member_objects();
        summarize_nested_writes(fn.entry);
        for (const Quad *q = fn.entry->next; q && !strcmp(q->op, "FORMAL"); q = q->next)
            summarize_nested_writes(q);
        for (Symbol *s = first_symbol(); s; s = s->next)
            if (!s->scope->parent) summarize_nested_writes(s->object_origin);
        summarize_global_objects(fn.symbol, fn.entry);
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
    if (fn.symbol && fn.return_type.kind == TYPE_CLASS) {
        ObjectValue summary = describe_object(value.place, fn.return_type.cls);
        if (summary.present) merge_value(&fn.symbol->returned, &summary);
        free_object_value(&summary);
    }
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

static Symbol *recursive_summary(Symbol *f)
{
    if (!f || f != fn.symbol || type_of_symbol(f).kind != TYPE_CLASS) return f;
    Symbol *prior = forward_function(f->owner, f->name);
    return prior ? prior : f;
}

Expr call_function(const char *name, int count, int line)
{
    const Expr *args = count ? arguments + argument_count - (size_t)count : NULL;
    Symbol *f = lookup(name);
    if (current_class && (!f || !f->scope->parent)) {
        Symbol *method = forward_function(current_class, name);
        if (method) f = method;
    }
    if (!f) f = forward_function(NULL, name);
    f = recursive_summary(f);
    Expr result = failed_expr();

    if (!f) {
        error_at(line, "undeclared function '%s'", name);
    } else if (f->kind != FUNCTION_SYMBOL && f->kind != METHOD) {
        error_at(line, "'%s' is not a function", name);
    } else if (arguments_match(f, qualified(f), args, count, line, true) && ready_to_call(f, line)
               && receiver_ready(f, "this", line) && parameters_ready(f, f->kind == METHOD ? "this" : NULL, args, line)) {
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
        m = recursive_summary(m);
        if (!m || (m->kind != METHOD && m->kind != ATTRIBUTE && m->kind != CONSTANT))
            error_at(line, "class '%s' has no method '%s'", type_name(receiver.type), name);
        else if (m->kind != METHOD)
            error_at(line, "'%s' is an attribute of class '%s', not a method",
                     name, type_name(receiver.type));
        else if (arguments_match(m, qualified(m), args, count, line, true) && ready_to_call(m, line)
                 && receiver_ready(m, receiver.place, line) && parameters_ready(m, receiver.place, args, line))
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
    class_entry = emit("CLASS", name, NULL, NULL);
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
    if (current_class && class_entry) {
        summarize_global_objects(current_class, class_entry);
        for (const Quad *q = class_entry->next; q; q = q->next) {
            if (!strcmp(q->op, "FUNC")) {
                while (q && strcmp(q->op, "ENDFUNC")) q = q->next;
                if (!q) break;
                continue;
            }
            if (q->callee) current_class->initializer_calls = true;
        }
    }
    restore_class_globals();
    free(class_unset);
    class_unset = NULL;
    class_unset_count = 0;
    emit("ENDCLASS", class_name, NULL, NULL);
    leave_scope();
    in_class = false;
    current_class = NULL;
    class_entry = NULL;
}

static void remap_fields(Symbol **list, Symbol *prior, Symbol *field)
{
    if (list) for (; *list; ++list) if (*list == prior) *list = field;
}

static void remap_field_value(ObjectValue *value, Symbol *prior, Symbol *field)
{
    for (; value; value = value->next) {
        value->source_path = replace_path_member(value->source_path, prior, field);
        remap_fields(value->fields, prior, field);
    }
}

static void remap_member(Symbol *prior, Symbol *field)
{
    if (!prior) return;
    field->used |= prior->used;
    field->initialized |= prior->initialized && !prior->has_default;
    for (int pass = 0; pass < 2; ++pass)
        for (Symbol *s = pass ? first_prototype() : first_symbol(); s; s = s->next) {
            remap_fields(s->fields, prior, field);
            remap_fields(s->reads, prior, field);
            for (FieldEffect *e = s->parameter_reads; e; e = e->next)
                { if (e->field == prior) e->field = field; e->path = replace_path_member(e->path, prior, field); }
            for (FieldEffect *e = s->parameter_writes; e; e = e->next)
                { if (e->field == prior) e->field = field; e->path = replace_path_member(e->path, prior, field); }
            remap_field_value(&s->returned, prior, field);
            remap_field_value(&s->object_default, prior, field);
            for (MemberValue *v = s->member_values; v; v = v->next) {
                if (v->member == prior) v->member = field;
                v->prefix = replace_path_member(v->prefix, prior, field);
                remap_field_value(&v->value, prior, field);
            }
            for (GlobalValue *v = s->global_values; v; v = v->next)
                remap_field_value(&v->value, prior, field);
        }
    for (const Quad *q = first_quad(); q; q = q->next) {
        if (q->written == prior) ((Quad *)q)->written = field;
        if (q->loaded_member == prior) ((Quad *)q)->loaded_member = field;
        for (InstanceWrite *w = q->instance_writes; w; w = w->next)
            if (w->field == prior) w->field = field;
        for (ObjectTransfer *w = q->object_transfers; w; w = w->next) {
            if (w->member == prior) w->member = field;
            w->destination_prefix = replace_path_member(w->destination_prefix, prior, field);
            w->source_path = replace_path_member(w->source_path, prior, field);
            remap_fields(w->fields, prior, field);
        }
    }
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
        if (!current_class) continue;
        remap_member(forward_attribute(current_class, s->name), s);
        if (s->class_type && s->has_default) {
            s->object_default = describe_object(symbol_place(s), s->class_type);
            for (const Quad *q = class_entry->next; q; q = q->next)
                if (!q->written && !strcmp(q->op, "=") && q->result && !strcmp(q->result, symbol_place(s))) {
                    ((Quad *)q)->written = s;
                    ((Quad *)q)->instance = class_entry;
                }
        }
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
    if (current_class && class_entry)
        for (Symbol *s = first_symbol(); s; s = s->next)
            if (s->kind == ATTRIBUTE && s->owner == current_class
                && binding_written(class_entry, class_entry, s, false))
                s->has_default = true;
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

        if (!failed && ready_to_call(c, line) && parameters_ready(c, NULL, NULL, line)) {
            preserve_switch_selector();
            preserve_arguments(count);
            QuadMark before = mark_quads();
            const Symbol *prior = c == current_class ? prototype_class(c) : NULL;
            if (c->initializer_calls || (prior && prior->initializer_calls))
                for (size_t i = argument_count - (size_t)count; i < argument_count; ++i) {
                    Expr *arg = &arguments[i];
                    if (!arg->place || arg->literal_text || arg->place[0] == '$') continue;
                    const char *copy = new_temp();
                    emit("=", arg->place, NULL, copy);
                    arg->place = copy;
                }
            const char *object = new_temp();
            Quad *allocation = emit("NEW", name, NULL, object);
            record_object_effects(allocation, c, object, NULL);
            record_call(allocation, c);
            /* Allocation executes field initializers before the constructor.
             * Check the constructor against that updated state. */
            if (!chosen || (ready_to_call(chosen, line) && parameters_ready(chosen, object, args, line))) {
                if (chosen) emit_call(chosen, object, args, count);
                result = (Expr){type_of_class(c), object, NULL};
            } else discard_quads_since(before);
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
    if (!f && fn.active && receiver.type.cls == current_class)
        f = forward_attribute(receiver.type.cls, name);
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
    const char *place = emit_field_load(field.receiver.place, field.place);
    if (field.type.kind == TYPE_CLASS)
        mark_quads().tail->loaded_member = field.field;
    return (Expr){field.type, place, NULL};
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
    class_entry = NULL;
    argument_count = 0;
}

void classes_cleanup(void)
{
    classes_recover();
    free(arguments);
    arguments = NULL;
    argument_capacity = 0;
}
