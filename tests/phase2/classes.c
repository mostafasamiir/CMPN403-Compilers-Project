/* Module test for src/classes.c (owner: Ali). It drives the functions the
 * grammar actions call, with hand-built operands, and checks the symbol
 * table, the diagnostics and the emitted quadruples. */
#include "classes.h"
#include "semantics.h"
#include <assert.h>
#include <string.h>

static Expr value(TypeKind kind, const char *place)
{
    return (Expr){type_of(kind), place, NULL};
}

static const Quad *quad_at(int index)
{
    const Quad *q = first_quad();
    while (index-- > 0) q = q->next;
    return q;
}

static bool quad_is(int index, const char *op, const char *a, const char *b, const char *r)
{
    const Quad *q = quad_at(index);
    return q && !strcmp(q->op, op)
        && (a ? q->arg1 && !strcmp(q->arg1, a) : !q->arg1)
        && (b ? q->arg2 && !strcmp(q->arg2, b) : !q->arg2)
        && (r ? q->result && !strcmp(q->result, r) : !q->result);
}

int main(void)
{
    /* class Box { int size; function int grow(float by) { return size; } } */
    begin_class("Box", 1);
    Symbol *box = lookup("Box");
    assert(box && box->kind == CLASS_SYMBOL && box->members);
    declare_variable("size", type_of(TYPE_INT), false, NULL, 2);
    note_attributes();
    Symbol *size = find_in_scope(box->members, "size");
    assert(size && size->kind == ATTRIBUTE && size->owner == box);

    begin_function("grow", type_of(TYPE_INT), 3);
    declare_parameter(type_of(TYPE_FLOAT), "by", 3);
    end_parameters();
    Symbol *grow = find_in_scope(box->members, "grow");
    assert(grow && grow->kind == METHOD && grow->owner == box);
    assert(!strcmp(grow->signature, "(float)") && grow->members);
    return_value(read_variable("size", 4), 4);
    end_function();
    end_class();
    assert(current_scope()->id == 0 && semantic_count() == 0);
    /* Members stay linked to their class after the scopes close. */
    assert(!lookup("grow") && find_in_scope(box->members, "grow") == grow);

    /* An object, a field write, a field read and a call with an int
     * argument that widens to the float parameter. */
    Symbol *b = insert_symbol("b", OBJECT, "Box", 6);
    b->class_type = box;
    b->initialized = true;
    Expr receiver = read_variable("b", 6);
    assert(receiver.type.kind == TYPE_CLASS && receiver.type.cls == box);

    FieldRef ref = resolve_field(receiver, "size", 7);
    assert(ref.field == size && !strcmp(ref.place, "Box.size"));
    Target target = field_target(ref, 7);
    assert(target.receiver && !strcmp(target.place, "Box.size"));
    Expr loaded = field_load(ref);
    assert(loaded.type.kind == TYPE_INT && loaded.place);

    arg_push(value(TYPE_INT, "2"));
    Expr result = call_method(receiver, "grow", 1, 8);
    assert(result.type.kind == TYPE_INT && result.place && semantic_count() == 0);

    int base = 0;
    while (!quad_is(base, "GETFIELD", "b", "Box.size", loaded.place)) ++base;
    /* The receiver is the first parameter, then each converted argument. */
    assert(quad_is(base + 1, "PARAM", "b", NULL, NULL));
    assert(quad_is(base + 2, "INTTOFLOAT", "2", NULL, quad_at(base + 2)->result));
    assert(quad_is(base + 3, "PARAM", quad_at(base + 2)->result, NULL, NULL));
    assert(quad_is(base + 4, "CALL", "Box.grow", "2", result.place));

    /* Each class check reports exactly one error. */
    int errors = semantic_count();
    arg_push(value(TYPE_STRING, "\"s\""));
    assert(type_is_error(call_method(receiver, "grow", 1, 9).type));
    assert(semantic_count() == ++errors);                      /* wrong type  */
    assert(type_is_error(call_method(receiver, "grow", 0, 9).type));
    assert(semantic_count() == ++errors);                      /* wrong count */
    assert(type_is_error(call_method(receiver, "shrink", 0, 9).type));
    assert(semantic_count() == ++errors);                      /* no method   */
    assert(!resolve_field(receiver, "weight", 9).field);
    assert(semantic_count() == ++errors);                      /* no field    */
    assert(type_is_error(this_expr(9).type));
    assert(semantic_count() == ++errors);                      /* this        */
    assert(type_is_error(new_object("Missing", 0, 9).type));
    assert(semantic_count() == ++errors);                      /* no class    */
    return_nothing(9);
    assert(semantic_count() == ++errors);                      /* no function */

    /* A receiver that already failed is silent. */
    Expr failed = failed_expr();
    assert(!resolve_field(failed, "size", 10).field);
    assert(type_is_error(call_method(failed, "grow", 0, 10).type));
    assert(semantic_count() == errors);

    /* Recovery closes the scopes of a discarded function. */
    begin_function("half", type_of(TYPE_INT), 11);
    assert(current_scope()->id != 0);
    classes_recover();
    assert(current_scope()->id == 0);

    classes_cleanup();
    compiler_cleanup();
    puts("PASS (functions, classes and objects)");
    return 0;
}
