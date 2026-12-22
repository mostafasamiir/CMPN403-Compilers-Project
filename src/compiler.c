#include "compiler.h"
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* A parse owns its strings, including tokens discarded during recovery. */
typedef struct Text {
    struct Text *next;
    char value[];
} Text;

typedef struct ScopeNode {
    Scope scope;
    struct ScopeNode *next;
} ScopeNode;

static Text *strings;
static Scope global;
static Scope *active = &global;
static ScopeNode *scopes;
static Symbol *symbols, *last_symbol;
static Symbol *prototypes;
static Symbol *retired;
static unsigned collection_pass;
bool collecting;
static Quad *quads, *last_quad;
static unsigned scope_id, symbol_id, temps, labels, allocation_id;
static int syntax_errors, semantic_errors;

static void *allocate(size_t size)
{
    void *p = calloc(1, size);
    if (!p) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    return p;
}

char *save_text(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    Text *s = allocate(sizeof *s + size);
    memcpy(s->value, text, size);
    s->next = strings;
    strings = s;
    return s->value;
}

char *save_format(const char *format, ...)
{
    va_list args, copy;
    va_start(args, format);
    va_copy(copy, args);
    int size = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if (size < 0) {
        fputs("Unable to format text\n", stderr);
        exit(EXIT_FAILURE);
    }
    Text *s = allocate(sizeof *s + (size_t)size + 1);
    vsnprintf(s->value, (size_t)size + 1, format, args);
    va_end(args);
    s->next = strings;
    strings = s;
    return s->value;
}

Scope *current_scope(void) { return active; }

Scope *enter_scope(void)
{
    ScopeNode *node = allocate(sizeof *node);
    node->next = scopes;
    scopes = node;
    node->scope.parent = active;
    node->scope.id = ++scope_id;
    active = &node->scope;
    return active;
}

void leave_scope(void)
{
    /* Closed scopes remain available for member lookup and reporting. */
    if (active->parent) active = active->parent;
}

Symbol *first_symbol(void) { return symbols; }
Symbol *first_prototype(void) { return prototypes; }

void add_binding(Symbol ***list, Symbol *symbol)
{
    size_t n = 0;
    while (*list && (*list)[n]) {
        if ((*list)[n] == symbol) return;
        ++n;
    }
    Symbol **grown = realloc(*list, (n + 2) * sizeof *grown);
    if (!grown) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    grown[n] = symbol;
    grown[n + 1] = NULL;
    *list = grown;
}

static MemberPath *member_paths;
static const MemberPath opaque_path = {NULL, NULL, 0, NULL};

const MemberPath *member_path(Symbol *member, const MemberPath *suffix)
{
    if (!member) return suffix;
    if (suffix && (!suffix->member || suffix->depth >= 32)) return &opaque_path;
    for (MemberPath *path = member_paths; path; path = path->allocated_next)
        if (path->member == member && path->next == suffix) return path;
    MemberPath *path = allocate(sizeof *path);
    path->member = member;
    path->next = suffix;
    path->depth = suffix ? suffix->depth + 1 : 1;
    path->allocated_next = member_paths;
    member_paths = path;
    return path;
}

const MemberPath *join_member_paths(const MemberPath *prefix, const MemberPath *suffix)
{
    if (!prefix) return suffix;
    if (!prefix->member) return &opaque_path;
    return member_path(prefix->member, join_member_paths(prefix->next, suffix));
}

const MemberPath *replace_path_member(const MemberPath *path, Symbol *old, Symbol *replacement)
{
    if (!path || !path->member) return path;
    return member_path(path->member == old ? replacement : path->member,
                       replace_path_member(path->next, old, replacement));
}

static bool same_paths(const MemberPath *a, const MemberPath *b)
{
    while (a && b) {
        if (!a->member || !b->member) return a->member == b->member;
        if (a->member->id != b->member->id) return false;
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

void add_field_effect(FieldEffect **effects, int parameter, Symbol *field)
{
    for (FieldEffect *e = *effects; e; e = e->next)
        if (!e->path && e->parameter == parameter && e->field == field) return;
    FieldEffect *e = allocate(sizeof *e);
    e->parameter = parameter;
    e->field = field;
    e->next = *effects;
    *effects = e;
}

void add_global_field_effect(FieldEffect **effects, Symbol *global, Symbol *field)
{
    for (FieldEffect *e = *effects; e; e = e->next)
        if (!e->path && e->global == global && e->field == field) return;
    FieldEffect *e = allocate(sizeof *e);
    e->parameter = -1;
    e->global = global;
    e->field = field;
    e->next = *effects;
    *effects = e;
}

void add_nested_field_effect(FieldEffect **effects, int parameter, Symbol *global, const MemberPath *path, Symbol *field)
{
    for (FieldEffect *e = *effects; e; e = e->next)
        if (e->parameter == parameter && e->global == global && e->path == path && e->field == field) return;
    FieldEffect *e = allocate(sizeof *e);
    e->parameter = parameter;
    e->global = global;
    e->path = path;
    e->field = field;
    e->next = *effects;
    *effects = e;
}

static bool same_writers(const int *a, const int *b)
{
    while (a && b && *a >= 0 && *b >= 0 && *a == *b) { ++a; ++b; }
    return (!a || *a < 0) && (!b || *b < 0);
}

void add_parameter_read(FieldEffect **effects, int parameter, Symbol *field, const int *writers)
{
    for (FieldEffect *e = *effects; e; e = e->next)
        if (!e->path && !e->global && e->parameter == parameter && e->field == field
            && same_writers(e->prior_writers, writers)) return;
    FieldEffect *e = allocate(sizeof *e);
    e->parameter = parameter;
    e->field = field;
    size_t count = 0;
    while (writers && writers[count] >= 0) ++count;
    if (count) {
        e->prior_writers = allocate((count + 1) * sizeof *e->prior_writers);
        memcpy(e->prior_writers, writers, (count + 1) * sizeof *e->prior_writers);
    }
    e->next = *effects;
    *effects = e;
}

static bool same_bindings(Symbol **a, Symbol **b)
{
    while (a && *a && b && *b && (*a)->id == (*b)->id) { ++a; ++b; }
    return (!a || !*a) && (!b || !*b);
}

static bool same_effects(const FieldEffect *a, const FieldEffect *b)
{
    while (a && b && a->parameter == b->parameter && a->field->id == b->field->id
           && ((!a->global && !b->global) || (a->global && b->global && a->global->id == b->global->id))
           && same_paths(a->path, b->path)
           && same_writers(a->prior_writers, b->prior_writers)) {
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

static bool same_value(const ObjectValue *a, const ObjectValue *b)
{
    while (a && b) {
        if (a->present != b->present || a->origin != b->origin || a->parameter != b->parameter
            || (a->origin == ORIGIN_NEW && !!a->allocation != !!b->allocation)
            || !((!a->global && !b->global) || (a->global && b->global && a->global->id == b->global->id))
            || !same_paths(a->source_path, b->source_path)
            || !same_bindings(a->fields, b->fields)) return false;
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

static bool same_global_values(const GlobalValue *a, const GlobalValue *b)
{
    while (a && b && a->global->id == b->global->id && same_value(&a->value, &b->value)) {
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

static bool same_member_values(const MemberValue *a, const MemberValue *b)
{
    while (a && b && a->member->id == b->member->id && a->parameter == b->parameter
           && ((!a->global && !b->global) || (a->global && b->global && a->global->id == b->global->id))
           && same_paths(a->prefix, b->prefix) && same_value(&a->value, &b->value)) {
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

static Symbol *current_binding(Symbol *old)
{
    if (!old || !old->prototype) return old;
    for (Symbol *s = symbols; s; s = s->next)
        if (s->id == old->id && s->kind == old->kind && !strcmp(s->name, old->name))
            return s;
    return old;
}

static void remap_bindings(Symbol **list)
{
    if (list) for (; *list; ++list) *list = current_binding(*list);
}

static const MemberPath *remap_path(const MemberPath *path)
{
    if (!path || !path->member) return path;
    return member_path(current_binding(path->member), remap_path(path->next));
}

static void remap_value(ObjectValue *value)
{
    for (; value; value = value->next) {
        value->global = current_binding(value->global);
        value->source_path = remap_path(value->source_path);
        remap_bindings(value->fields);
    }
}

void free_object_value(ObjectValue *value)
{
    ObjectValue *next = value->next;
    free(value->fields);
    while (next) {
        ObjectValue *following = next->next;
        free(next->fields);
        free(next);
        next = following;
    }
    *value = (ObjectValue){0};
}

/* Replay collection until forward-call summaries stabilize. Keep previous
 * tables alive because a rejected declaration may still refer to one. */
bool finish_collection(void)
{
    discard_quads_since((QuadMark){0});
    bool stable = prototypes != NULL;
    Symbol *old = prototypes;
    for (Symbol *s = symbols; s; s = s->next) {
        if (!old || s->id != old->id || s->has_default != old->has_default
            || s->initializer_calls != old->initializer_calls || !same_bindings(s->requires, old->requires)
            || !same_bindings(s->initializes, old->initializes)
            || !same_bindings(s->reads, old->reads)
            || !same_bindings(s->fields, old->fields)
            || !same_effects(s->parameter_reads, old->parameter_reads)
            || !same_effects(s->parameter_writes, old->parameter_writes)
            || !same_value(&s->returned, &old->returned)
            || !same_value(&s->object_default, &old->object_default)
            || !same_global_values(s->global_values, old->global_values)
            || !same_member_values(s->member_values, old->member_values)) stable = false;
        if (old) old = old->next;
        remap_bindings(s->requires);
        remap_bindings(s->initializes);
        remap_bindings(s->reads);
        remap_bindings(s->fields);
        for (FieldEffect *e = s->parameter_reads; e; e = e->next)
            { e->field = current_binding(e->field); e->global = current_binding(e->global); e->path = remap_path(e->path); }
        for (FieldEffect *e = s->parameter_writes; e; e = e->next)
            { e->field = current_binding(e->field); e->global = current_binding(e->global); e->path = remap_path(e->path); }
        remap_value(&s->returned);
        remap_value(&s->object_default);
        for (MemberValue *v = s->member_values; v; v = v->next) {
            v->member = current_binding(v->member);
            v->global = current_binding(v->global);
            v->prefix = remap_path(v->prefix);
            remap_value(&v->value);
        }
        for (GlobalValue *v = s->global_values; v; v = v->next) {
            v->global = current_binding(v->global);
            remap_value(&v->value);
        }
    }
    if (old) stable = false;
    if (prototypes) {
        Symbol *tail = prototypes;
        while (tail->next) tail = tail->next;
        tail->next = retired;
        retired = prototypes;
    }
    prototypes = symbols;
    for (Symbol *s = prototypes; s; s = s->next) {
        s->prototype = true;
        if (s->kind == ATTRIBUTE || (s->kind == CONSTANT && s->owner)) {
            s->used = false;
            s->initialized = s->has_default;
        }
    }
    bool again = !stable && ++collection_pass <= symbol_id + 1;
    symbols = last_symbol = NULL;
    active = &global;
    scope_id = symbol_id = temps = labels = allocation_id = 0;
    syntax_errors = semantic_errors = 0;
    collecting = again;
    return again;
}

/* Snapshot unset bindings before parsing a branch, loop or definition.
 * The extra slot also lets a function retain a terminated list of writes. */
static bool include_unset(const Symbol *s, bool globals_only)
{
    if (s->initialized || (s->kind != VARIABLE && s->kind != OBJECT)) return false;
    if (globals_only) return !s->scope->parent;
    for (Scope *scope = active; scope; scope = scope->parent)
        if (s->scope == scope) return true;
    return false;
}

Symbol **uninitialized_symbols(bool globals_only, size_t *count)
{
    *count = 0;
    for (Symbol *s = symbols; s; s = s->next)
        if (include_unset(s, globals_only)) ++*count;
    if (!*count) return NULL;
    Symbol **result = allocate((*count + 1) * sizeof *result);
    size_t i = 0;
    for (Symbol *s = symbols; s; s = s->next)
        if (include_unset(s, globals_only)) result[i++] = s;
    return result;
}

Symbol *find_in_scope(const Scope *scope, const char *name)
{
    for (Symbol *s = symbols; s; s = s->next)
        if (s->scope == scope && strcmp(s->name, name) == 0)
            return s;
    return NULL;
}

Symbol *lookup(const char *name)
{
    /* The closest declaration shadows names in outer scopes. */
    for (Scope *scope = active; scope; scope = scope->parent) {
        Symbol *s = find_in_scope(scope, name);
        if (s) return s;
    }
    return NULL;
}

Symbol *insert_symbol(const char *name, SymbolKind kind, const char *type, int line)
{
    /* The calling rule chooses the diagnostic for a duplicate. */
    if (find_in_scope(active, name)) return NULL;
    Symbol *s = allocate(sizeof *s);
    s->id = ++symbol_id;
    s->name = save_text(name);
    s->kind = kind;
    s->type = save_text(type ? type : "-");
    s->line = line;
    s->scope = active;
    if (active == &global && (kind == VARIABLE || kind == OBJECT))
        for (Symbol *f = prototypes; f; f = f->next)
            if (f->initializes)
                for (Symbol **p = f->initializes; *p; ++p)
                    if (!strcmp((*p)->name, name)) *p = s;
    if (last_symbol) last_symbol->next = s;
    else symbols = s;
    last_symbol = s;
    return s;
}

const Quad *first_quad(void) { return quads; }

QuadMark mark_quads(void) { return (QuadMark){last_quad, temps}; }

void record_call(Quad *call, const Symbol *callee)
{
    call->callee = callee;
    if (!callee->initializes) return;
    size_t count = 0;
    for (Symbol **p = callee->initializes; *p; ++p)
        if (!(*p)->initialized) ++count;
    if (!count) return;
    call->undo = allocate((count + 1) * sizeof *call->undo);
    size_t i = 0;
    for (Symbol **p = callee->initializes; *p; ++p)
        if (!(*p)->initialized) {
            call->undo[i++] = *p;
            (*p)->initialized = true;
        }
}

const Quad *nested_origin(const Quad *parent, Symbol *field)
{
    if (!parent) return NULL;
    bool fresh = !strcmp(parent->op, "NEW");
    bool external = !strcmp(parent->op, "FUNC") || !strcmp(parent->op, "FORMAL")
        || !strcmp(parent->op, "GLOBAL") || !strcmp(parent->op, "MEMBER");
    if (!external && (!fresh || !field->object_default.present
        || field->object_default.origin != ORIGIN_NEW || field->object_default.next)) return NULL;
    for (NestedOrigin *n = parent->nested_origins; n; n = n->next)
        if (n->member == field) return n->origin;
    NestedOrigin *n = allocate(sizeof *n);
    n->member = field;
    n->origin = allocate(sizeof *n->origin);
    n->origin->op = fresh ? "NEW" : "MEMBER";
    n->origin->allocation = fresh ? new_allocation_id() : 0;
    n->origin->instance = parent;
    n->origin->written = field;
    if (fresh && field->object_default.fields)
        for (Symbol **p = field->object_default.fields; *p; ++p)
            add_binding(&n->origin->initial_fields, *p);
    n->next = parent->nested_origins;
    ((Quad *)parent)->nested_origins = n;
    return n->origin;
}

static void free_nested_origins(Quad *q)
{
    while (q->nested_origins) {
        NestedOrigin *n = q->nested_origins;
        q->nested_origins = n->next;
        free_nested_origins(n->origin);
        free(n->origin);
        free(n);
    }
    free(q->initial_fields);
}

/* A rejected step is removed after its body has been checked. Its
 * initialization effects have already been undone before the body. */
void discard_between(Quad *before, Quad *after)
{
    Quad **link = before ? &before->next : &quads;
    while (*link != after) {
        Quad *q = *link;
        *link = q->next;
        if (!after && q->undo)
            for (Symbol **p = q->undo; *p; ++p) (*p)->initialized = false;
        while (q->instance_writes) {
            InstanceWrite *next = q->instance_writes->next;
            free(q->instance_writes);
            q->instance_writes = next;
        }
        while (q->object_transfers) {
            ObjectTransfer *next = q->object_transfers->next;
            if (q->object_transfers->owns_origin) {
                free_nested_origins(q->object_transfers->origin);
                free(q->object_transfers->origin);
            }
            free(q->object_transfers->fields);
            free(q->object_transfers);
            q->object_transfers = next;
        }
        free(q->undo);
        free_nested_origins(q);
        free(q);
    }
}

void discard_quads_since(QuadMark mark)
{
    discard_between(mark.tail, NULL);
    last_quad = mark.tail;
    temps = mark.temps;
}

Quad *emit(const char *op, const char *arg1, const char *arg2, const char *result)
{
    /* Copy operands so callers can reuse their formatting buffers. */
    Quad *q = allocate(sizeof *q);
    q->op = save_text(op);
    if (!strcmp(op, "NEW")) q->allocation = new_allocation_id();
    q->arg1 = save_text(arg1);
    q->arg2 = save_text(arg2);
    q->result = save_text(result);
    if (last_quad) last_quad->next = q;
    else quads = q;
    last_quad = q;
    return q;
}

static const char *generated(char prefix, unsigned id)
{
    /* '$' cannot start a source identifier. */
    char name[32];
    snprintf(name, sizeof name, "$%c%u", prefix, id);
    return save_text(name);
}

unsigned new_allocation_id(void) { return ++allocation_id; }
const char *new_temp(void) { return generated('t', ++temps); }
const char *new_label(void) { return generated('L', ++labels); }

void syntax_error(int line, const char *message)
{
    ++syntax_errors;
    if (!collecting) fprintf(stderr, "line %d: %s\n", line, message);
}

void semantic_error(int line, const char *message)
{
    ++semantic_errors;
    if (!collecting) fprintf(stderr, "line %d: semantic error: %s\n", line, message);
}

int syntax_count(void) { return syntax_errors; }
int semantic_count(void) { return semantic_errors; }

void print_report(FILE *out)
{
    static const char *const kinds[] = {
        "variable", "constant", "parameter", "function", "class",
        "attribute", "method", "object", "constructor"
    };
    fprintf(out, "Syntax errors: %d\nSemantic errors: %d\n", syntax_errors, semantic_errors);
    fprintf(out, "Quadruples%s\n", syntax_errors || semantic_errors ? " (incomplete)" : "");
    for (Quad *q = quads; q; q = q->next)
        fprintf(out, "(%s, %s, %s, %s)\n", q->op, q->arg1 ? q->arg1 : "-",
                q->arg2 ? q->arg2 : "-", q->result ? q->result : "-");

    fputs("Symbol table\nID Name Kind Type Scope Line Initialized Used Owner Members Signature\n", out);
    for (Symbol *s = symbols; s; s = s->next)
        fprintf(out, "%u %s %s %s %u %d %d %d %u %u %s\n", s->id, s->name,
                kinds[s->kind], s->type, s->scope->id, s->line, s->initialized,
                s->used, s->owner ? s->owner->id : 0, s->members ? s->members->id : 0,
                s->signature ? s->signature : "-");
}

void compiler_cleanup(void)
{
    while (member_paths) {
        MemberPath *next = member_paths->allocated_next;
        free(member_paths);
        member_paths = next;
    }
    discard_quads_since((QuadMark){0});
    if (last_symbol) last_symbol->next = prototypes;
    else symbols = prototypes;
    if (prototypes) {
        Symbol *tail = prototypes;
        while (tail->next) tail = tail->next;
        tail->next = retired;
    } else if (last_symbol) last_symbol->next = retired;
    else symbols = retired;
    prototypes = retired = NULL;
    collection_pass = 0;
    while (symbols) {
        Symbol *next = symbols->next;
        free(symbols->initializes);
        free(symbols->requires);
        free(symbols->fields);
        free(symbols->reads);
        if (symbols->object_origin) free_nested_origins(symbols->object_origin);
        free(symbols->object_origin);
        free_object_value(&symbols->returned);
        free_object_value(&symbols->object_default);
        while (symbols->member_values) {
            MemberValue *next_member = symbols->member_values->next;
            free_object_value(&symbols->member_values->value);
            free(symbols->member_values);
            symbols->member_values = next_member;
        }
        while (symbols->global_values) {
            GlobalValue *next_value = symbols->global_values->next;
            free_object_value(&symbols->global_values->value);
            free(symbols->global_values);
            symbols->global_values = next_value;
        }
        while (symbols->parameter_reads) {
            FieldEffect *next_effect = symbols->parameter_reads->next;
            free(symbols->parameter_reads->prior_writers);
            free(symbols->parameter_reads);
            symbols->parameter_reads = next_effect;
        }
        while (symbols->parameter_writes) {
            FieldEffect *next_effect = symbols->parameter_writes->next;
            free(symbols->parameter_writes->prior_writers);
            free(symbols->parameter_writes);
            symbols->parameter_writes = next_effect;
        }
        free(symbols);
        symbols = next;
    }
    while (scopes) {
        ScopeNode *next = scopes->next;
        free(scopes);
        scopes = next;
    }
    while (strings) {
        Text *next = strings->next;
        free(strings);
        strings = next;
    }
    active = &global;
    last_symbol = NULL;
    last_quad = NULL;
    scope_id = symbol_id = temps = labels = allocation_id = 0;
    syntax_errors = semantic_errors = 0;
}
