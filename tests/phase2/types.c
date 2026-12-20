/* Module test for src/types.c (owner: Mostafa).
 * Uses real symbol records from compiler.c; no parser needed. */
#include "types.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { \
        if (!(cond)) { \
            ++failures; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

static const Type INT_T = {TYPE_INT, NULL};

static void built_in_types(void)
{
    CHECK(type_equal(type_of(TYPE_INT), type_of(TYPE_INT)));
    CHECK(!type_equal(type_of(TYPE_INT), type_of(TYPE_FLOAT)));
    CHECK(type_is_numeric(type_of(TYPE_INT)));
    CHECK(type_is_numeric(type_of(TYPE_FLOAT)));
    CHECK(!type_is_numeric(type_of(TYPE_CHAR)));
    CHECK(type_is_error(type_error()));
    CHECK(!type_is_error(INT_T));
    CHECK(!strcmp(type_name(type_of(TYPE_INT)), "int"));
    CHECK(!strcmp(type_name(type_of(TYPE_FLOAT)), "float"));
    CHECK(!strcmp(type_name(type_of(TYPE_CHAR)), "char"));
    CHECK(!strcmp(type_name(type_of(TYPE_STRING)), "string"));
    CHECK(!strcmp(type_name(type_of(TYPE_BOOL)), "bool"));
    CHECK(!strcmp(type_name(type_of(TYPE_VOID)), "void"));
    CHECK(!strcmp(type_name(type_error()), "<error>"));
}

static void class_identity(const Symbol *box, const Symbol *point)
{
    Type b = type_of_class(box);
    CHECK(b.kind == TYPE_CLASS && b.cls == box);
    CHECK(type_equal(b, type_of_class(box)));
    CHECK(!type_equal(b, type_of_class(point)));
    CHECK(!type_equal(b, INT_T));
    CHECK(!strcmp(type_name(b), "Box"));
}

static void named_and_symbol_types(const Symbol *box)
{
    CHECK(type_equal(type_named("float"), type_of(TYPE_FLOAT)));
    CHECK(type_equal(type_named("bool"), type_of(TYPE_BOOL)));
    CHECK(type_equal(type_named("Box"), type_of_class(box)));
    CHECK(type_is_error(type_named("Missing")));

    Symbol *count = insert_symbol("count", VARIABLE, "int", 10);
    CHECK(type_equal(type_of_symbol(count), INT_T));

    Symbol *b = insert_symbol("b", OBJECT, "Box", 11);
    b->class_type = (Symbol *)box;
    CHECK(type_equal(type_of_symbol(b), type_of_class(box)));

    /* A variable whose name is not a type must not be taken as one. */
    CHECK(type_is_error(type_named("count")));

    enter_scope();
    Symbol *inner = insert_symbol("Box", CLASS_SYMBOL, NULL, 12);
    CHECK(type_equal(type_named("Box"), type_of_class(inner)));
    CHECK(!type_assignable(type_named("Box"), type_of_symbol(b)));
    leave_scope();
    CHECK(type_equal(type_named("Box"), type_of_symbol(b)));
}

static void return_types(void)
{
    Symbol *reset = insert_symbol("reset", FUNCTION_SYMBOL, NULL, 13);
    Symbol *clear = insert_symbol("clear", METHOD, "void", 14);
    Symbol *get = insert_symbol("get", METHOD, "int", 15);
    CHECK(type_of_symbol(reset).kind == TYPE_VOID);
    CHECK(type_of_symbol(clear).kind == TYPE_VOID);
    CHECK(type_equal(type_of_symbol(get), INT_T));
    CHECK(type_is_error(type_named("void")));
    CHECK(type_is_error(type_of_symbol(lookup("Box"))));

    int before = semantic_count();
    CHECK(!check_assignment(16, INT_T, type_of_symbol(reset), "assignment to 'x'"));
    CHECK(semantic_count() == before + 1);
}

static void assignability(const Symbol *box, const Symbol *point)
{
    Type f = type_of(TYPE_FLOAT), s = type_of(TYPE_STRING);
    CHECK(type_assignable(INT_T, INT_T));
    CHECK(type_assignable(f, INT_T));             /* widening */
    CHECK(!type_assignable(INT_T, f));            /* no narrowing */
    CHECK(!type_assignable(INT_T, s));
    CHECK(!type_assignable(type_of(TYPE_BOOL), INT_T));
    CHECK(!type_assignable(INT_T, type_of(TYPE_CHAR)));
    CHECK(type_assignable(type_of_class(box), type_of_class(box)));
    CHECK(!type_assignable(type_of_class(box), type_of_class(point)));
    CHECK(!type_assignable(INT_T, type_of(TYPE_VOID)));
    CHECK(type_assignable(INT_T, type_error()));  /* already reported */
    CHECK(type_assignable(type_error(), s));
}

static void arithmetic(void)
{
    Type f = type_of(TYPE_FLOAT), s = type_of(TYPE_STRING);
    CHECK(type_equal(type_binary("+", INT_T, INT_T), INT_T));
    CHECK(type_equal(type_binary("*", INT_T, f), f));
    CHECK(type_equal(type_binary("/", f, INT_T), f));
    CHECK(type_equal(type_binary("-", f, f), f));
    CHECK(type_is_error(type_binary("+", s, INT_T)));
    CHECK(type_is_error(type_binary("+", s, s)));
    CHECK(type_is_error(type_binary("*", type_of(TYPE_BOOL), INT_T)));
    CHECK(type_equal(type_binary("%", INT_T, INT_T), INT_T));
    CHECK(type_is_error(type_binary("%", f, INT_T)));
    CHECK(type_is_error(type_binary("+", type_of(TYPE_VOID), INT_T)));
}

static void comparisons_and_logic(const Symbol *box, const Symbol *point)
{
    Type b = type_of(TYPE_BOOL), c = type_of(TYPE_CHAR), s = type_of(TYPE_STRING);
    CHECK(type_equal(type_binary("<", INT_T, type_of(TYPE_FLOAT)), b));
    CHECK(type_equal(type_binary(">=", c, c), b));
    CHECK(type_is_error(type_binary("<", s, s)));
    CHECK(type_is_error(type_binary("<", b, b)));
    CHECK(type_equal(type_binary("==", s, s), b));
    CHECK(type_equal(type_binary("!=", INT_T, type_of(TYPE_FLOAT)), b));
    CHECK(type_equal(type_binary("==", b, b), b));
    CHECK(type_is_error(type_binary("==", b, INT_T)));
    CHECK(type_equal(type_binary("==", type_of_class(box), type_of_class(box)), b));
    CHECK(type_is_error(type_binary("==", type_of_class(box), type_of_class(point))));
    CHECK(type_equal(type_binary("&&", b, b), b));
    CHECK(type_equal(type_binary("||", b, b), b));
    CHECK(type_is_error(type_binary("&&", INT_T, b)));
    CHECK(type_is_error(type_binary("^", INT_T, INT_T)));   /* unknown op */
}

static void unary(void)
{
    Type f = type_of(TYPE_FLOAT), b = type_of(TYPE_BOOL);
    CHECK(type_equal(type_unary("-", INT_T), INT_T));
    CHECK(type_equal(type_unary("-", f), f));
    CHECK(type_is_error(type_unary("-", b)));
    CHECK(type_equal(type_unary("!", b), b));
    CHECK(type_is_error(type_unary("!", INT_T)));
}

static void diagnostics(void)
{
    Type s = type_of(TYPE_STRING), f = type_of(TYPE_FLOAT);
    int before = semantic_count();

    CHECK(type_is_error(check_binary(20, "*", s, INT_T)));
    CHECK(semantic_count() == before + 1);

    /* An operand that already failed must not produce a second error. */
    CHECK(type_is_error(check_binary(21, "+", type_error(), INT_T)));
    CHECK(type_is_error(check_unary(22, "-", type_error())));
    CHECK(semantic_count() == before + 1);

    CHECK(type_equal(check_binary(23, "+", INT_T, f), f));
    CHECK(type_is_error(check_unary(24, "!", INT_T)));
    CHECK(semantic_count() == before + 2);

    CHECK(!check_assignment(25, INT_T, s, "assignment to 'x'"));
    CHECK(semantic_count() == before + 3);
    CHECK(check_assignment(26, f, INT_T, "assignment to 'y'"));
    CHECK(check_assignment(27, INT_T, type_error(), "assignment to 'z'"));
    CHECK(semantic_count() == before + 3);
}

int main(void)
{
    Symbol *box = insert_symbol("Box", CLASS_SYMBOL, NULL, 1);
    Symbol *point = insert_symbol("Point", CLASS_SYMBOL, NULL, 2);

    built_in_types();
    class_identity(box, point);
    named_and_symbol_types(box);
    return_types();
    assignability(box, point);
    arithmetic();
    comparisons_and_logic(box, point);
    unary();
    diagnostics();

    compiler_cleanup();
    if (failures) {
        printf("%d type check(s) failed\n", failures);
        return 1;
    }
    puts("PASS (Phase II types)");
    return 0;
}
