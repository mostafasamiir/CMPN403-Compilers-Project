/* Blocks, scopes and control flow (owner: Amira).
 * Quadruples and checks are described in docs/control_flow_blocks.md. */
#include "control.h"
#include <stdlib.h>
#include <string.h>

/*
 * Every block, if, loop and switch that is still open is kept on a
 * stack. The innermost one is on top. Each entry remembers its labels,
 * so the parts of a construct (its condition, its body, its end) can
 * find them, and `break` / `continue` can find the loop they belong to.
 */

typedef enum { BLOCK, IF, LOOP, SWITCH } Kind;

typedef struct Read {
    Symbol *symbol;
    int line;
    struct Read *next;
} Read;

typedef struct Construct {
    Kind kind;
    bool opened_scope;   /* BLOCK and for: did it enter a new scope?   */
    const char *start;   /* LOOP: the top of the loop                  */
    const char *step;    /* LOOP: where `continue` jumps               */
    const char *body;    /* for: the body; SWITCH: the current case    */
    const char *next;    /* IF: the else part; SWITCH: next case test  */
    const char *end;     /* where `break` jumps, and the end of an IF  */
    Expr value;          /* SWITCH: the value being tested             */
    int labels;          /* SWITCH: case/default labels seen so far    */
    bool has_default;    /* SWITCH: a `default:` was seen              */
    Expr *cases;         /* SWITCH: case values seen */
    size_t case_count, case_capacity;
    Symbol **unset;
    size_t unset_count;
    bool dead;
    Read *reads;
    Quad *step_label, *step_jump, *body_label;
    bool reading_step;
    struct Construct *outer;       /* the construct around this one   */
} Construct;

static Construct *top;           /* innermost open construct */
static bool reuse_scope;         /* set by use_scope_for_body() */

static Construct *push(Kind kind)
{
    Construct *c = calloc(1, sizeof *c);
    if (!c) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    c->kind = kind;
    c->outer = top;
    top = c;
    return c;
}

/* Save only unset symbols. Assignment can only change false to true. */
static void save_unset(Construct *c)
{
    c->unset = uninitialized_symbols(false, &c->unset_count);
}

static void restore_unset(Construct *c)
{
    for (size_t i = 0; i < c->unset_count; ++i)
        c->unset[i]->initialized = false;
    free(c->unset);
    c->unset = NULL;
    c->unset_count = 0;
}

static void pop(void)
{
    Construct *c = top;
    if (!c) return;
    if (c->reading_step || c->dead) restore_unset(c);
    if (c->opened_scope) leave_scope();
    top = c->outer;
    free(c->cases);
    free(c->unset);
    while (c->reads) {
        Read *read = c->reads;
        c->reads = read->next;
        free(read);
    }
    free(c);
}

static Quad *label(const char *name) { return emit("LABEL", NULL, NULL, name); }
static Quad *jump(const char *name)  { return emit("JMP", NULL, NULL, name); }

static int jump_false(Expr condition, const char *target)
{
    Quad *q = emit("JF", condition.place, NULL, target);
    if (condition.type.kind == TYPE_BOOL && condition.literal_text)
        q->branch_truth = strcmp(condition.literal_text, "true") == 0 ? 1 : -1;
    return q->branch_truth;
}

/* Conditions must be bool. An expression that already failed a check
 * (TYPE_ERROR) was reported before, so it is not reported again. */
static void check_condition(int line, const char *construct, Expr cond)
{
    if (type_is_error(cond.type) || cond.type.kind == TYPE_BOOL) return;
    char message[160];
    snprintf(message, sizeof message, "condition of '%s' must be bool, got %s",
             construct, type_name(cond.type));
    semantic_error(line, message);
}

/* ---- Blocks and scopes ------------------------------------------ */

void open_block(void)
{
    Construct *c = push(BLOCK);
    if (reuse_scope) {
        reuse_scope = false;     /* a function body: keep the parameter scope */
    } else {
        enter_scope();
        c->opened_scope = true;
    }
}

void close_block(void) { pop(); }

void use_scope_for_body(void) { reuse_scope = true; }

void reset_control(void)
{
    while (top) pop();
    while (current_scope()->parent) leave_scope();
    reuse_scope = false;
}

/* ---- if-then-else -----------------------------------------------
 *       cond
 *       (JF, cond, -, Lelse)
 *       then-part
 *       (JMP, -, -, Lend)       only if there is an else
 *   Lelse:
 *       else-part
 *   Lend:
 */

void if_test(int line, Expr cond)
{
    check_condition(line, "if", cond);
    Construct *c = push(IF);
    c->next = new_label();
    c->value = cond;
    c->dead = jump_false(cond, c->next) == -1;
    if (c->dead) save_unset(c);
}

void if_else(void)
{
    if (top->dead) restore_unset(top);
    top->dead = top->value.type.kind == TYPE_BOOL && top->value.literal_text
        && strcmp(top->value.literal_text, "true") == 0;
    if (top->dead) save_unset(top);
    top->end = new_label();
    jump(top->end);
    label(top->next);
}

void if_end(void)
{
    label(top->end ? top->end : top->next);
    pop();
}

/* ---- while ------------------------------------------------------
 *   Lstart:
 *       cond
 *       (JF, cond, -, Lend)
 *       body
 *       (JMP, -, -, Lstart)
 *   Lend:
 *   continue -> Lstart     break -> Lend
 */

void while_begin(void)
{
    Construct *c = push(LOOP);
    c->start = new_label();
    c->step = c->start;
    c->end = new_label();
    label(c->start);
}

void while_test(int line, Expr cond)
{
    check_condition(line, "while", cond);
    top->dead = jump_false(cond, top->end) == -1;
    if (top->dead) save_unset(top);
}

void while_end(void)
{
    jump(top->start);
    label(top->end);
    pop();
}

/* ---- repeat-until -----------------------------------------------
 *   Lstart:
 *       body
 *   Lcheck:
 *       cond
 *       (JF, cond, -, Lstart)   repeat while the condition is false
 *   Lend:
 *   continue -> Lcheck     break -> Lend
 */

void repeat_begin(void)
{
    Construct *c = push(LOOP);
    c->start = new_label();
    c->step = new_label();
    c->end = new_label();
    label(c->start);
}

void repeat_until(void) { label(top->step); }

void repeat_end(int line, Expr cond)
{
    check_condition(line, "repeat-until", cond);
    jump_false(cond, top->start);
    label(top->end);
    pop();
}

/* ---- for --------------------------------------------------------
 * The step is written before the body in the source, so the code jumps
 * over it the first time:
 *       start                   int i = 0
 *   Lcond:
 *       cond
 *       (JF, cond, -, Lend)
 *       (JMP, -, -, Lbody)
 *   Lstep:
 *       step                    i++
 *       (JMP, -, -, Lcond)
 *   Lbody:
 *       body
 *       (JMP, -, -, Lstep)
 *   Lend:
 *   continue -> Lstep     break -> Lend
 * A variable declared in the start part belongs to the loop's own scope.
 */

void for_begin(void)
{
    Construct *c = push(LOOP);
    enter_scope();
    c->opened_scope = true;
    c->start = new_label();
    c->step = new_label();
    c->body = new_label();
    c->end = new_label();
}

void for_condition(void) { label(top->start); }

/* The extra index past the final instruction represents normal exit.
 * For a for-loop body, only fall-through and continue reach the step. */
static size_t label_index(const Quad *const *code, size_t count, const char *name)
{
    for (size_t i = 0; i < count; ++i)
        if (strcmp(code[i]->op, "LABEL") == 0 && strcmp(code[i]->result, name) == 0)
            return i;
    return count;
}

bool reaches_exit(const Quad *entry, const Symbol *without_write, const char *step)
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
        if (without_write) {
            if (q->written == without_write) continue;
            if (q->callee && q->callee->initializes) {
                Symbol **p = q->callee->initializes;
                while (*p && *p != without_write) ++p;
                if (*p) continue;
            }
        }
        if (strcmp(q->op, "RETURN") == 0) {
            if (without_write && !step) visited[count] = true;
            continue;
        }
        bool jump = strcmp(q->op, "JMP") == 0;
        bool conditional = strcmp(q->op, "JF") == 0;
        bool take_branch = jump || (conditional && q->branch_truth != 1);
        bool take_next = !jump && (!conditional || q->branch_truth != -1);
        if (take_branch) {
            size_t target = label_index(code, count, q->result);
            if ((target != count || !step || strcmp(q->result, step) == 0) && !visited[target]) {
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

bool defer_step_read(Symbol *symbol, int line)
{
    if (!top || !top->reading_step) return false;
    Read *read = malloc(sizeof *read);
    if (!read) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    *read = (Read){symbol, line, top->reads};
    top->reads = read;
    return true;
}

void for_step(int line, Expr cond)
{
    check_condition(line, "for", cond);
    top->dead = jump_false(cond, top->end) == -1;
    jump(top->body);
    top->step_label = label(top->step);
    top->reading_step = true;
    save_unset(top);
}

void for_body(void)
{
    /* Keep the step's writes separate from the first body iteration. */
    size_t writes = 0;
    for (size_t i = 0; i < top->unset_count; ++i) {
        Symbol *s = top->unset[i];
        if (s->initialized) {
            s->initialized = false;
            if (!top->dead) top->unset[writes++] = s;
        }
    }
    if (!top->dead) top->unset_count = writes;
    top->reading_step = false;
    top->step_jump = jump(top->start);
    top->body_label = label(top->body);
}

void for_end(void)
{
    bool valid = true;
    for (Read *read = top->reads; read; read = read->next) {
        Symbol *s = read->symbol;
        if (!top->dead && reaches_exit(top->body_label, s, top->step)) {
            semantic_error(read->line, save_format("%s '%s' is used before being initialized",
                           s->kind == OBJECT ? "object" : "variable", s->name));
            valid = false;
        }
    }
    if (!valid) discard_between(top->step_label, top->step_jump);
    else if (!top->dead && top->unset_count
             && reaches_exit(top->body_label, NULL, top->step))
        for (size_t i = 0; i < top->unset_count; ++i)
            top->unset[i]->initialized = true;
    jump(top->step);
    label(top->end);
    pop();
}

/* ---- switch -----------------------------------------------------
 * Each case compares the value, and jumps to the next case's test if
 * it is not equal. A case body that does not end with `break` falls
 * through into the next case's body, skipping that case's test:
 *       (==, x, 1, $t1)
 *       (JF, $t1, -, Lnext1)
 *   Lbody1:
 *       case 1 body
 *       (JMP, -, -, Lbody2)     fall through
 *   Lnext1:
 *       (==, x, 2, $t2)
 *       (JF, $t2, -, Lnext2)
 *   Lbody2:
 *       case 2 body
 *       (JMP, -, -, Lbody3)
 *   Lnext2:
 *   Lbody3:                     default: no test
 *       default body
 *   Lend:
 *   break -> Lend
 */

void switch_begin(int line, Expr value)
{
    Construct *c = push(SWITCH);
    if (value.type.kind == TYPE_VOID) {
        semantic_error(line, "switch expression must produce a value");
        value = failed_expr();
    }
    c->value = value;
    c->end = new_label();
}

/* Start a new case or default: the previous body falls through to the
 * new body, and a failed test continues here. */
static void new_case_body(void)
{
    Construct *c = top;
    c->body = new_label();
    if (c->labels > 0) jump(c->body);
    if (c->next) {
        label(c->next);
        c->next = NULL;
    }
    c->labels++;
}

void case_begin(void) { new_case_body(); }

static bool same_case(Expr a, Expr b)
{
    if (a.literal_text && b.literal_text
        && type_is_numeric(a.type) && type_is_numeric(b.type))
        return strtod(a.literal_text, NULL) == strtod(b.literal_text, NULL);
    const char *left = a.literal_text ? a.literal_text : a.place;
    const char *right = b.literal_text ? b.literal_text : b.place;
    return left && right && strcmp(left, right) == 0;
}

void case_test(int line, Expr value)
{
    Construct *c = top;
    char message[160];

    if (c->has_default) {
        semantic_error(line, "'case' after 'default' can never be reached; put 'default' last");
    }
    /* Bonus: the same case value twice. */
    for (size_t i = 0; i < c->case_count; i++) {
        if (same_case(c->cases[i], value)) {
            snprintf(message, sizeof message, "duplicate case value %s",
                     value.literal_text ? value.literal_text : value.place);
            semantic_error(line, message);
            break;
        }
    }
    if (value.place) {
        if (c->case_count == c->case_capacity) {
            size_t capacity = c->case_capacity ? c->case_capacity * 2 : 16;
            Expr *grown = realloc(c->cases, capacity * sizeof *grown);
            if (!grown) {
                fputs("Out of memory\n", stderr);
                exit(EXIT_FAILURE);
            }
            c->cases = grown;
            c->case_capacity = capacity;
        }
        c->cases[c->case_count++] = value;
    }

    Expr equal = binary_expr(line, "==", c->value, value);
    /* After one Boolean literal fails, its opposite is exhaustive. */
    if (c->value.type.kind == TYPE_BOOL && value.type.kind == TYPE_BOOL
        && value.literal_text && !equal.literal_text) {
        for (size_t i = 0; i < c->case_count; ++i) {
            Expr prior = c->cases[i];
            if (prior.type.kind == TYPE_BOOL && prior.literal_text
                && strcmp(prior.literal_text, value.literal_text) != 0)
                equal.literal_text = "true";
        }
    }
    c->next = new_label();
    jump_false(equal, c->next);
    label(c->body);
}

void default_label(int line)
{
    Construct *c = top;
    if (c->has_default) semantic_error(line, "more than one 'default' in a switch");
    c->has_default = true;
    new_case_body();
    label(c->body);
}

void switch_end(void)
{
    if (top->next) label(top->next);
    label(top->end);
    pop();
}

/* ---- break and continue ----------------------------------------- */

void break_statement(int line)
{
    /* The nearest loop or switch; blocks and ifs are skipped. */
    for (Construct *c = top; c; c = c->outer) {
        if (c->kind == LOOP || c->kind == SWITCH) {
            jump(c->end);
            return;
        }
    }
    semantic_error(line, "'break' is not inside a loop or switch");
}

void continue_statement(int line)
{
    /* The nearest loop; a switch has no `continue` target. */
    for (Construct *c = top; c; c = c->outer) {
        if (c->kind == LOOP) {
            jump(c->step);
            return;
        }
    }
    semantic_error(line, "'continue' is not inside a loop");
}
