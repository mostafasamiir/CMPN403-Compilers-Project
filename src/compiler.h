#ifndef COMPILER_H
#define COMPILER_H

#include <stdio.h>
#include <stdbool.h>

typedef enum {
    VARIABLE, CONSTANT, PARAMETER, FUNCTION_SYMBOL, CLASS_SYMBOL,
    ATTRIBUTE, METHOD, OBJECT, CONSTRUCTOR
} SymbolKind;

typedef struct Scope {
    unsigned id;
    struct Scope *parent;
} Scope;

typedef struct FieldEffect {
    int parameter;
    struct Symbol *field;
    struct FieldEffect *next;
} FieldEffect;

typedef struct InstanceWrite {
    const struct Quad *instance;
    const char *place;
    struct Symbol *field;
    struct InstanceWrite *next;
} InstanceWrite;

typedef struct Symbol {
    unsigned id;
    const char *name, *type;
    SymbolKind kind;
    int line;
    bool initialized, used;
    Scope *scope, *members;
    struct Symbol *owner, *class_type;
    const char *signature;
    struct Symbol **initializes; /* null-terminated globals guaranteed by a call */
    struct Symbol **requires, **fields, **reads;
    FieldEffect *parameter_reads, *parameter_writes;
    bool prototype, has_default;
    struct Symbol *next;
} Symbol;

typedef struct Quad {
    const char *op, *arg1, *arg2, *result;
    struct Quad *next;
    int branch_truth;   /* JF only: -1 false, 0 unknown, 1 true */
    Symbol *written;    /* direct assignment */
    const Symbol *callee;
    const struct Quad *instance; /* NEW instruction identifying a known receiver */
    InstanceWrite *instance_writes;
    int formal_index;
    bool unknown_receiver;
    const char *receiver;
    Symbol **undo;      /* globals first initialized by a discarded call */
} Quad;

/* Returned pointers live until compiler_cleanup(), except discarded quads. */
char *save_text(const char *text);
char *save_format(const char *format, ...);
Scope *current_scope(void);
Scope *enter_scope(void);
void leave_scope(void);
Symbol *first_symbol(void);
Symbol *first_prototype(void);
extern bool collecting;
bool finish_collection(void);
void add_field_effect(FieldEffect **effects, int parameter, Symbol *field);
void add_binding(Symbol ***list, Symbol *symbol);
Symbol **uninitialized_symbols(bool globals_only, size_t *count);
Symbol *find_in_scope(const Scope *scope, const char *name);
Symbol *lookup(const char *name);
Symbol *insert_symbol(const char *name, SymbolKind kind, const char *type, int line);

const Quad *first_quad(void);
typedef struct {
    Quad *tail;
    unsigned temps;
} QuadMark;
QuadMark mark_quads(void);
void discard_quads_since(QuadMark mark);
void discard_between(Quad *before, Quad *after);
void record_call(Quad *call, const Symbol *callee);
Quad *emit(const char *op, const char *arg1, const char *arg2, const char *result);
const char *new_temp(void);
const char *new_label(void);

void syntax_error(int line, const char *message);
void semantic_error(int line, const char *message);
int syntax_count(void);
int semantic_count(void);
void print_report(FILE *out);
void compiler_cleanup(void);

#endif
