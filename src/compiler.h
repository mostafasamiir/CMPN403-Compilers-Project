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

/* Immutable member paths are interned for the lifetime of the parse.
 * NULL denotes the receiver itself. A path with no member is opaque. */
typedef struct MemberPath {
    struct Symbol *member;
    const struct MemberPath *next;
    unsigned depth;
    struct MemberPath *allocated_next;
} MemberPath;

typedef struct FieldEffect {
    int parameter;
    struct Symbol *global;
    const MemberPath *path;
    struct Symbol *field;
    int *prior_writers;
    struct FieldEffect *next;
} FieldEffect;

typedef struct InstanceWrite {
    const struct Quad *instance;
    const char *place;
    struct Symbol *field;
    struct InstanceWrite *next;
} InstanceWrite;

typedef enum {
    ORIGIN_UNKNOWN, ORIGIN_NEW, ORIGIN_THIS, ORIGIN_PARAMETER, ORIGIN_GLOBAL
} ObjectOrigin;

typedef struct ObjectValue {
    ObjectOrigin origin;
    unsigned allocation;
    int parameter;
    struct Symbol *global;
    const MemberPath *source_path;
    struct Symbol **fields;
    bool present;
    struct ObjectValue *next;
} ObjectValue;

typedef struct GlobalValue {
    struct Symbol *global;
    ObjectValue value;
    struct GlobalValue *next;
} GlobalValue;

typedef struct MemberValue {
    struct Symbol *member;
    int parameter;
    struct Symbol *global;
    const MemberPath *prefix;
    ObjectValue value;
    struct MemberValue *next;
} MemberValue;

typedef struct NestedOrigin {
    struct Symbol *member;
    struct Quad *origin;
    struct NestedOrigin *next;
} NestedOrigin;

typedef struct ObjectTransfer {
    const char *place;
    const char *alias;
    struct Symbol *member;
    const MemberPath *destination_prefix;
    const MemberPath *source_path;
    struct Quad *origin;
    unsigned source_allocation;
    bool owns_origin;
    struct Symbol **fields;
    struct ObjectTransfer *next;
} ObjectTransfer;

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
    struct Quad *object_origin;
    ObjectValue returned, object_default;
    GlobalValue *global_values;
    MemberValue *member_values;
    bool prototype, has_default, initializer_calls;
    struct Symbol *next;
} Symbol;

typedef struct Quad {
    const char *op, *arg1, *arg2, *result;
    struct Quad *next;
    int branch_truth;   /* JF only: -1 false, 0 unknown, 1 true */
    Symbol *written;    /* direct assignment */
    Symbol *loaded_member;
    const Symbol *callee;
    const struct Quad *instance; /* NEW instruction identifying a known receiver */
    InstanceWrite *instance_writes;
    int formal_index;
    unsigned allocation;
    bool unknown_receiver, pending_object_result;
    const char *receiver;
    ObjectTransfer *object_transfers;
    NestedOrigin *nested_origins;
    Symbol **initial_fields;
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
void add_global_field_effect(FieldEffect **effects, Symbol *global, Symbol *field);
void add_nested_field_effect(FieldEffect **effects, int parameter, Symbol *global, const MemberPath *path, Symbol *field);
const MemberPath *member_path(Symbol *member, const MemberPath *suffix);
const MemberPath *join_member_paths(const MemberPath *prefix, const MemberPath *suffix);
const MemberPath *replace_path_member(const MemberPath *path, Symbol *old, Symbol *replacement);
void add_parameter_read(FieldEffect **effects, int parameter, Symbol *field, const int *writers);
const Quad *global_object_origin(const char *place);
unsigned new_allocation_id(void);
const Quad *nested_origin(const Quad *parent, Symbol *field);
void free_object_value(ObjectValue *value);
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
