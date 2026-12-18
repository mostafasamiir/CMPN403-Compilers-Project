#include "compiler.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    char name[] = "x";
    Symbol *outer = insert_symbol(name, VARIABLE, "int", 1);
    name[0] = 'y';
    assert(outer && lookup("x") == outer);
    assert(!insert_symbol("x", CONSTANT, "int", 2));
    outer->initialized = true;

    Scope *inner = enter_scope();
    assert(lookup("x") == outer);
    Symbol *local = insert_symbol("x", VARIABLE, "float", 3);
    assert(local && lookup("x") == local);
    leave_scope();
    assert(lookup("x") == outer && find_in_scope(inner, "x") == local);
    assert(first_symbol() == outer && outer->next == local);

    Symbol *cls = insert_symbol("Box", CLASS_SYMBOL, NULL, 4);
    cls->members = enter_scope();
    Symbol *method = insert_symbol("get", METHOD, "int", 5);
    method->owner = cls;
    method->signature = save_text("()");
    leave_scope();
    assert(!lookup("get") && find_in_scope(cls->members, "get") == method);

    const char *temp = new_temp();
    const char *label = new_label();
    assert(strcmp(temp, new_temp()) && strcmp(label, new_label()));
    assert(strcmp(temp, label));
    emit("+", name, "1", temp);
    name[0] = 'z';
    emit("JMP", NULL, NULL, label);
    assert(!strcmp(first_quad()->arg1, "y"));
    assert(!strcmp(first_quad()->next->result, label));

    semantic_error(6, "test diagnostic");
    assert(semantic_count() == 1 && !syntax_count());
    FILE *report = tmpfile();
    assert(report);
    print_report(report);
    rewind(report);
    char output[2048] = {0};
    assert(fread(output, 1, sizeof output - 1, report) > 0);
    fclose(report);
    assert(strstr(output, "Semantic errors: 1"));
    assert(strstr(output, "Quadruples (incomplete)"));
    assert(strstr(output, "(+, y, 1, $t1)"));
    assert(strstr(output, "(JMP, -, -, $L1)"));
    assert(strstr(output, "2 x variable float 1 3"));
    assert(strstr(output, "get method int"));
    compiler_cleanup();
    assert(!first_symbol() && !first_quad() && !semantic_count());
    assert(current_scope()->id == 0);
    puts("PASS (Phase II infrastructure)");
    return 0;
}
