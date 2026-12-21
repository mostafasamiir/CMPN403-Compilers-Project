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
static Quad *quads, *last_quad;
static unsigned scope_id, symbol_id, temps, labels;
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
    if (last_symbol) last_symbol->next = s;
    else symbols = s;
    last_symbol = s;
    return s;
}

const Quad *first_quad(void) { return quads; }

QuadMark mark_quads(void) { return (QuadMark){last_quad, temps}; }

void discard_quads_since(QuadMark mark)
{
    Quad **link = mark.tail ? &mark.tail->next : &quads;
    while (*link) {
        Quad *q = *link;
        *link = q->next;
        free(q);
    }
    last_quad = mark.tail;
    temps = mark.temps;
}

Quad *emit(const char *op, const char *arg1, const char *arg2, const char *result)
{
    /* Copy operands so callers can reuse their formatting buffers. */
    Quad *q = allocate(sizeof *q);
    q->op = save_text(op);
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

const char *new_temp(void) { return generated('t', ++temps); }
const char *new_label(void) { return generated('L', ++labels); }

void syntax_error(int line, const char *message)
{
    ++syntax_errors;
    fprintf(stderr, "line %d: %s\n", line, message);
}

void semantic_error(int line, const char *message)
{
    ++semantic_errors;
    fprintf(stderr, "line %d: semantic error: %s\n", line, message);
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
    while (symbols) {
        Symbol *next = symbols->next;
        free(symbols);
        symbols = next;
    }
    discard_quads_since((QuadMark){0});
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
    scope_id = symbol_id = temps = labels = 0;
    syntax_errors = semantic_errors = 0;
}
