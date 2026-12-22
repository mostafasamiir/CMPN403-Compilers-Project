/* Blocks, scopes and control flow (owner: Amira).
 * Quadruples and checks are described in docs/control_flow_blocks.md. */
#include "control.h"
#include "classes.h"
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
    const char *receiver;
    const Symbol *callee;
    const Quad *point;
    bool field;
    Symbol *nested_field;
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
    const Quad *entry;
    bool dead;
    Read *reads;
    Quad *step_label, *step_jump, *body_label;
    bool reading_step, reading_case;
    struct Construct *outer;       /* the construct around this one   */
} Construct;

const Quad *analysis_point;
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

/* Only bindings unset on entry can change at a join. Keep the marker
 * before the first instruction, including when the program starts here. */
static void save_unset(Construct *c)
{
    c->entry = mark_quads().tail;
    c->unset = uninitialized_symbols(false, &c->unset_count);
}

static void restore_unset(Construct *c)
{
    for (size_t i = 0; i < c->unset_count; ++i)
        c->unset[i]->initialized = false;
}

static void pop(void)
{
    Construct *c = top;
    if (!c) return;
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

/* Build the graph once per join, then reuse it for every unset binding.
 * Index count denotes fall-through. Missing labels are jumps out of
 * the fragment, such as a break targeting an enclosing loop. */
typedef struct {
    const char *name;
    size_t index;
} Label;

typedef struct {
    const Quad *quad;
    const char *predicate;
    bool inverted;
    size_t target;
    bool next, visited;
} Node;

typedef struct {
    Node *nodes;
    size_t *pending;
    size_t count, goal;
    const Quad *instance;
} Flow;

static int compare_labels(const void *a, const void *b)
{
    return strcmp(((const Label *)a)->name, ((const Label *)b)->name);
}

static Flow build_flow(const Quad *entry, const char *step, bool include_returns)
{
    const Quad *first = entry ? entry->next : first_quad();
    size_t count = 0;
    for (const Quad *q = first; q; q = q->next) ++count;
    Node *nodes = calloc(count + 1, sizeof *nodes);
    size_t *pending = calloc(count + 1, sizeof *pending);
    Label *labels = calloc(count + 1, sizeof *labels);
    if (!nodes || !pending || !labels) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    size_t n = 0, index = 0, goal = count;
    if (analysis_point && analysis_point == entry) goal = 0;
    for (const Quad *q = first; q; q = q->next, ++index) {
        nodes[index].quad = q;
        if (analysis_point == q) goal = index + 1;
        if (strcmp(q->op, "LABEL") == 0)
            labels[n++] = (Label){q->result, index};
    }
    qsort(labels, n, sizeof *labels, compare_labels);
    for (size_t i = 0; i < count; ++i) {
        const Quad *q = nodes[i].quad;
        nodes[i].target = count + 1; /* no branch */
        /* A declaration between a top-level write and read is skipped
         * at runtime. A function's own analysis starts after FUNC. */
        const char *end = !strcmp(q->op, "FUNC") ? "ENDFUNC"
            : !strcmp(q->op, "CLASS") ? "ENDCLASS" : NULL;
        if (end) {
            size_t j = i + 1;
            while (j < count && strcmp(nodes[j].quad->op, end)) ++j;
            if (j < count) nodes[i].target = j + 1;
            continue;
        }
        if (strcmp(q->op, "RETURN") == 0) {
            if (include_returns) nodes[i].target = count;
            continue;
        }
        bool jump = strcmp(q->op, "JMP") == 0;
        bool conditional = strcmp(q->op, "JF") == 0;
        if (conditional && q->arg1 && !q->branch_truth) {
            const char *operand = q->arg1;
            if (i && !strcmp(nodes[i-1].quad->op, "NOT")
                && !strcmp(nodes[i-1].quad->result, operand)) {
                operand = nodes[i-1].quad->arg1;
                nodes[i].inverted = true;
            }
            if (operand && operand[0] != '$') nodes[i].predicate = operand;
        }
        nodes[i].next = !jump && (!conditional || q->branch_truth != -1);
        if (jump || (conditional && q->branch_truth != 1)) {
            Label key = {q->result, 0};
            const Label *target = bsearch(&key, labels, n, sizeof *labels, compare_labels);
            if (target) nodes[i].target = target->index;
            else if (step && strcmp(q->result, step) == 0)
                nodes[i].target = count; /* continue reaches the for update */
        }
    }
    free(labels);
    return (Flow){nodes, pending, count, goal, NULL};
}

static void free_flow(Flow flow)
{
    free(flow.pending);
    free(flow.nodes);
}

static bool writes(const Quad *q, const Symbol *symbol, const Quad *instance)
{
    if (symbol->kind == ATTRIBUTE) {
        for (InstanceWrite *w = q->instance_writes; w; w = w->next)
            if (w->instance == instance && w->field == symbol
                && (instance || !strcmp(w->place, "this"))) return true;
        if (q->instance != instance || q->unknown_receiver) return false;
        if (q->callee && q->callee->fields)
            for (Symbol **p = q->callee->fields; *p; ++p)
                if (*p == symbol) return true;
    }
    if (q->written == symbol) return true;
    if (q->callee && q->callee->initializes)
        for (Symbol **p = q->callee->initializes; *p; ++p)
            if (*p == symbol) return true;
    return false;
}

/* Trace a receiver backwards through reachable predecessors. Copy
 * instructions change the operand being traced. Visiting each (point,
 * operand) once also terminates on loops containing object copies. */
typedef struct {
    size_t point;
    const char *place;
    Symbol *member;
} AliasState;

static void *grow_array(void *array, size_t count, size_t size)
{
    void *grown = realloc(array, count * size);
    if (!grown) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    return grown;
}

static void add_alias_state(AliasState **states, size_t *count, size_t point, const char *place, Symbol *member)
{
    for (size_t i = 0; i < *count; ++i)
        if ((*states)[i].point == point && (*states)[i].member == member && !strcmp((*states)[i].place, place)) return;
    *states = grow_array(*states, *count + 1, sizeof **states);
    (*states)[(*count)++] = (AliasState){point, place, member};
}

static void add_instance(const Quad ***instances, size_t *count, const Quad *instance)
{
    for (size_t i = 0; i < *count; ++i)
        if ((*instances)[i] == instance) return;
    *instances = grow_array((void *)*instances, *count + 1, sizeof **instances);
    (*instances)[(*count)++] = instance;
}

static void mark_reachable(Flow flow)
{
    size_t pending = 1;
    flow.pending[0] = 0;
    flow.nodes[0].visited = true;
    /* Compute all reachable points, including the current end. */
    while (pending) {
        size_t i = flow.pending[--pending];
        if (i == flow.goal || i == flow.count) continue;
        Node *node = &flow.nodes[i];
        size_t target = node->target;
        if (target <= flow.count && !flow.nodes[target].visited) {
            flow.nodes[target].visited = true;
            flow.pending[pending++] = target;
        }
        if (node->next && !flow.nodes[i + 1].visited) {
            flow.nodes[i + 1].visited = true;
            flow.pending[pending++] = i + 1;
        }
    }
}

typedef struct {
    size_t point;
    const char *left, *right;
} AliasPair;

static void add_alias_pair(AliasPair **pairs, size_t *count,
                           size_t point, const char *left, const char *right)
{
    if (!strcmp(left, right)) return;
    for (size_t i = 0; i < *count; ++i)
        if ((*pairs)[i].point == point && !strcmp((*pairs)[i].left, left)
            && !strcmp((*pairs)[i].right, right)) return;
    *pairs = grow_array(*pairs, *count + 1, sizeof **pairs);
    (*pairs)[(*count)++] = (AliasPair){point, left, right};
}

/* A pair is definitely aliased when every reaching path reduces both
 * operands to the same binding before encountering distinct definitions. */
static const char *before_definition(const Quad *q, const char *place)
{
    const char *source = NULL;
    bool rebound = false;
    for (ObjectTransfer *w = q->object_transfers; w; w = w->next) {
        if (w->member || strcmp(w->place, place)) continue;
        if (!w->alias || w->source_member || (rebound && strcmp(source, w->alias))) return NULL;
        rebound = true;
        source = w->alias;
    }
    if (rebound) return source;
    if (!strcmp(q->op, "FORMAL") && !strcmp(q->arg1, place)) return NULL;
    if (!q->result || strcmp(q->result, place) || !strcmp(q->op, "SETFIELD")) return place;
    return !strcmp(q->op, "=") ? q->arg1 : NULL;
}

static bool aliases_at(Flow flow, size_t point, const char *left, const char *right)
{
    if (!left || !right) return false;
    AliasPair *pairs = NULL;
    size_t count = 0;
    add_alias_pair(&pairs, &count, point, left, right);
    bool same = true;
    for (size_t j = 0; j < count && same; ++j) {
        AliasPair pair = pairs[j];
        if (!pair.point) { same = false; break; }
        for (size_t i = 0; i < flow.count; ++i) {
            Node *node = &flow.nodes[i];
            if (i == flow.goal || !node->visited || (node->target != pair.point
                && !(node->next && i + 1 == pair.point))) continue;
            const char *a = before_definition(node->quad, pair.left);
            const char *b = before_definition(node->quad, pair.right);
            if (!a || !b) { same = false; break; }
            add_alias_pair(&pairs, &count, i, a, b);
        }
    }
    free(pairs);
    return same;
}

bool definite_alias(const Quad *entry, const char *left, const char *right)
{
    if (!left || !right) return false;
    if (!strcmp(left, right)) return true;
    Flow flow = build_flow(entry, NULL, false);
    mark_reachable(flow);
    bool same = flow.nodes[flow.goal].visited && aliases_at(flow, flow.goal, left, right);
    free_flow(flow);
    return same;
}

static bool writes_through(Flow flow, size_t point, const Quad *q,
                           const char *place, const Symbol *field)
{
    if (q->written == field && !strcmp(q->op, "SETFIELD")
        && aliases_at(flow, point, q->arg1, place)) return true;
    if (q->receiver && q->callee && q->callee->fields)
        for (Symbol **p = q->callee->fields; *p; ++p)
            if (*p == field && aliases_at(flow, point, q->receiver, place)) return true;
    for (InstanceWrite *w = q->instance_writes; w; w = w->next)
        if (w->field == field && aliases_at(flow, point, w->place, place)) return true;
    return false;
}

static void add_origin(const Quad ***instances, size_t *count, const Quad *origin,
                       Symbol *member, const Symbol *field)
{
    if (member) origin = nested_origin(origin, member);
    if (origin && field && origin->initial_fields)
        for (Symbol **p = origin->initial_fields; *p; ++p) if (*p == field) return;
    add_instance(instances, count, origin);
}

static const Quad **trace_instances(const Quad *entry, const char *place, size_t *count,
                                    const Quad *instance, const Symbol *field, Symbol *member);

/* Distinguish definitely separate parents from potential aliases. A
 * conditional store through a possible alias contributes both the old
 * child and the assigned child to a subsequent read. */
static bool possibly_aliases(const Quad *entry, Flow flow, size_t point,
                             const char *left, const char *right)
{
    if (!left || !right) return false;
    const Quad *saved = analysis_point;
    const Quad *mark = point ? flow.nodes[point - 1].quad : entry;
    if (!mark) return true;
    analysis_point = mark;
    size_t left_count, right_count;
    const Quad **a = trace_instances(entry, left, &left_count, NULL, NULL, NULL);
    const Quad **b = trace_instances(entry, right, &right_count, NULL, NULL, NULL);
    analysis_point = saved;
    bool possible = false;
    for (size_t i = 0; i < left_count; ++i)
        for (size_t j = 0; j < right_count; ++j)
            if (!a[i] || !b[j] || a[i] == b[j]) possible = true;
    free(a);
    free(b);
    return possible;
}

static const Quad **trace_instances_for_predicate(const Quad *entry, const char *place, size_t *count,
                                    const Quad *instance, const Symbol *field, Symbol *member,
                                    const char *predicate, bool truth)
{
    Flow flow = build_flow(entry, NULL, false);
    if (predicate)
        for (size_t i = 0; i < flow.count; ++i) {
            Node *node = &flow.nodes[i];
            if (!node->predicate || strcmp(node->predicate, predicate)) continue;
            if (truth != node->inverted) node->target = flow.count + 1;
            else node->next = false;
        }
    mark_reachable(flow);
    const Quad **instances = NULL;
    *count = 0;
    AliasState *states = NULL;
    size_t n = 0;
    if (flow.nodes[flow.goal].visited)
        add_alias_state(&states, &n, flow.goal, place, member);
    for (size_t j = 0; j < n; ++j) {
        AliasState state = states[j];
        if (!state.point) add_origin(&instances, count,
            entry && !strcmp(state.place, "this") ? entry
            : entry && (!strcmp(entry->op, "FUNC") || !strcmp(entry->op, "CLASS")) ? global_object_origin(state.place) : NULL,
            state.member, field);
        for (size_t i = 0; i < flow.count; ++i) {
            Node *node = &flow.nodes[i];
            if (i == flow.goal || !node->visited || (node->target != state.point
                && !(node->next && i + 1 == state.point))) continue;
            const Quad *q = node->quad;
            if (field && writes(q, field, instance)) continue;
            /* Resolve a direct object-valued member assignment at the
             * point where it occurred, before following the parent copy. */
            if (state.member && q->written == state.member) {
                const char *receiver = !strcmp(q->op, "SETFIELD") ? q->arg1 : "this";
                const char *value = !strcmp(q->op, "SETFIELD") ? q->result : q->arg1;
                bool same = aliases_at(flow, i, receiver, state.place);
                if (same || possibly_aliases(entry, flow, i, receiver, state.place))
                    add_alias_state(&states, &n, i, value, NULL);
                if (same) continue;
            }
            bool rebound = false;
            for (ObjectTransfer *w = q->object_transfers; w; w = w->next) {
                if (w->member) {
                    if (w->member != state.member) continue;
                    bool same = aliases_at(flow, i, w->place, state.place);
                    if (!same && !possibly_aliases(entry, flow, i, w->place, state.place)) continue;
                    rebound |= same;
                } else {
                    if (strcmp(w->place, state.place)) continue;
                    rebound = true;
                }
                Symbol *remaining = w->member ? NULL : state.member;
                bool initialized = false;
                if (field && !remaining && w->fields)
                    for (Symbol **p = w->fields; *p; ++p)
                        if (*p == field) initialized = true;
                if (initialized) continue;
                if (w->alias && w->source_member && remaining) {
                    /* Resolve the returned member at the call boundary
                     * before following a further member selection. */
                    const Quad *saved = analysis_point;
                    const Quad *mark = i ? flow.nodes[i - 1].quad : entry;
                    if (!mark || i >= flow.goal) add_instance(&instances, count, NULL);
                    else {
                        analysis_point = mark;
                        size_t origins_count;
                        const Quad **origins = trace_instances(entry, w->alias, &origins_count,
                                                               NULL, NULL, w->source_member);
                        analysis_point = saved;
                        for (size_t k = 0; k < origins_count; ++k)
                            add_origin(&instances, count, origins[k], remaining, field);
                        free(origins);
                    }
                } else if (w->alias)
                    add_alias_state(&states, &n, i, w->alias, w->source_member ? w->source_member : remaining);
                else add_origin(&instances, count, w->origin, remaining, field);
            }
            if (rebound) continue;
            if (field && !state.member && writes_through(flow, i, q, state.place, field)) continue;
            if (!strcmp(q->op, "FORMAL") && !strcmp(q->arg1, state.place))
                add_origin(&instances, count, q, state.member, field);
            else if (q->result && !strcmp(q->result, state.place)
                     && strcmp(q->op, "SETFIELD")) {
                if (!strcmp(q->op, "NEW") || q->pending_object_result)
                    add_origin(&instances, count, q, state.member, field);
                else if (!strcmp(q->op, "=")) add_alias_state(&states, &n, i, q->arg1, state.member);
                else if (q->loaded_member && !state.member) add_alias_state(&states, &n, i, q->arg1, q->loaded_member);
                else add_instance(&instances, count, NULL);
            } else add_alias_state(&states, &n, i, state.place, state.member);
        }
    }
    free(states);
    free_flow(flow);
    return instances;
}

/* A stable Boolean binding has one value across repeated tests, even
 * if unrelated objects are written between them. Try its two valuations
 * separately. Limit the split to one binding to keep tracing bounded. */
static const char *stable_alias_predicate(Flow flow)
{
    for (size_t i = 0; i < flow.count; ++i) {
        const char *name = flow.nodes[i].predicate;
        if (!name) continue;
        Symbol *binding = NULL;
        for (Symbol *s = first_symbol(); s; s = s->next)
            if ((s->kind == VARIABLE || s->kind == PARAMETER || s->kind == CONSTANT)
                && !strcmp(s->type, "bool") && !strcmp(symbol_place(s), name)) {
                binding = s;
                break;
            }
        if (!binding) continue;
        size_t uses = 0;
        bool stable = true;
        for (size_t j = 0; j < flow.count; ++j) {
            Node *node = &flow.nodes[j];
            const Quad *q = node->quad;
            if (node->predicate && !strcmp(node->predicate, name)) {
                if (j < i) { stable = false; break; }
                ++uses;
            }
            if (j >= i && ((node->target <= i && node->target <= j)
                || (!binding->scope->parent && q->callee)
                || (q->result && !strcmp(q->result, name) && strcmp(q->op, "SETFIELD")))) {
                stable = false;
                break;
            }
        }
        if (stable && uses > 1) return name;
    }
    return NULL;
}

static const Quad **trace_instances(const Quad *entry, const char *place, size_t *count,
                                    const Quad *instance, const Symbol *field, Symbol *member)
{
    Flow flow = build_flow(entry, NULL, false);
    const char *predicate = stable_alias_predicate(flow);
    free_flow(flow);
    const Quad **instances = trace_instances_for_predicate(entry, place, count, instance, field,
                                                            member, predicate, false);
    if (predicate) {
        size_t other_count;
        const Quad **other = trace_instances_for_predicate(entry, place, &other_count, instance,
                                                             field, member, predicate, true);
        for (size_t i = 0; i < other_count; ++i) add_instance(&instances, count, other[i]);
        free(other);
    }
    return instances;
}

const Quad **reaching_instances(const Quad *entry, const char *place, size_t *count)
{
    return trace_instances(entry, place, count, NULL, NULL, NULL);
}

const Quad **reaching_member_instances(const Quad *entry, const char *place, Symbol *member, size_t *count)
{
    return trace_instances(entry, place, count, NULL, NULL, member);
}

bool member_field_missing(const Quad *entry, const char *place, Symbol *member,
                          const Quad *instance, const Symbol *field)
{
    size_t count;
    const Quad **missing = trace_instances(entry, place, &count, instance, field, member);
    bool result = false;
    for (size_t i = 0; i < count; ++i)
        if (missing[i] == instance) result = true;
    free(missing);
    return result;
}

bool instance_field_missing(const Quad *entry, const char *place,
                            const Quad *instance, const Symbol *field)
{
    return member_field_missing(entry, place, NULL, instance, field);
}

static bool follow(Flow flow, const Symbol *without_write, const char *predicate, bool truth)
{
    Node *nodes = flow.nodes;
    for (size_t i = 0; i <= flow.count; ++i) nodes[i].visited = false;
    size_t size = 1;
    flow.pending[0] = 0;
    nodes[0].visited = true;
    while (size) {
        size_t i = flow.pending[--size];
        if (i == flow.goal) return true;
        if (i == flow.count) continue;
        if (without_write && writes(nodes[i].quad, without_write, flow.instance)) continue;
        bool fixed = predicate && nodes[i].predicate && !strcmp(nodes[i].predicate, predicate);
        bool condition = truth != nodes[i].inverted;
        size_t target = nodes[i].target;
        if ((!fixed || !condition) && target <= flow.count && !nodes[target].visited) {
            nodes[target].visited = true;
            flow.pending[size++] = target;
        }
        if ((!fixed || condition) && nodes[i].next && !nodes[i + 1].visited) {
            nodes[i + 1].visited = true;
            flow.pending[size++] = i + 1;
        }
    }
    return false;
}

/* A repeated Boolean test has the same value until a write or a call
 * could change it. Check both valuations before accepting a path. */
static bool reaches(Flow flow, const Symbol *without_write)
{
    if (!follow(flow, without_write, NULL, false)) return false;
    for (size_t i = 0; i < flow.count; ++i) {
        const char *name = flow.nodes[i].predicate;
        if (!name) continue;
        size_t uses = 0;
        bool stable = true;
        for (size_t j = 0; j < flow.count; ++j) {
            Node *n = &flow.nodes[j];
            const Quad *q = n->quad;
            if (n->predicate && !strcmp(n->predicate, name)) {
                if (j < i) { stable = false; break; }
                ++uses;
            }
            if (q->callee || !strcmp(q->op, "SETFIELD") || (q->result && !strcmp(q->result, name))) {
                stable = false;
                break;
            }
        }
        if (stable && uses > 1 && !follow(flow, without_write, name, false)
            && !follow(flow, without_write, name, true)) return false;
    }
    return true;
}

bool binding_written(const Quad *entry, const Quad *instance, const Symbol *field, bool include_returns)
{
    Flow flow = build_flow(entry, NULL, include_returns);
    flow.instance = instance;
    bool written = reaches(flow, NULL) && !reaches(flow, field);
    free_flow(flow);
    return written;
}

bool can_fall_through(const Quad *entry)
{
    Flow flow = build_flow(entry, NULL, false);
    bool result = reaches(flow, NULL);
    free_flow(flow);
    return result;
}

/* A binding is definite precisely when the join is reachable, but
 * becomes unreachable after cutting every path at its first write. */
void definite_writes(const Quad *entry, Symbol **unset, size_t count, bool include_returns)
{
    if (!count) return;
    Flow flow = build_flow(entry, NULL, include_returns);
    bool reachable = reaches(flow, NULL);
    for (size_t i = 0; i < count; ++i) {
        Symbol *s = unset[i];
        s->initialized = reachable && !reaches(flow, s);
    }
    free_flow(flow);
}

static void merge_paths(Construct *c)
{
    definite_writes(c->entry, c->unset, c->unset_count, false);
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
    while (top) {
        restore_unset(top);
        pop();
    }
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
    save_unset(c);
    jump_false(cond, c->next);
}

void if_else(void)
{
    restore_unset(top);
    top->end = new_label();
    jump(top->end);
    label(top->next);
}

void if_end(void)
{
    label(top->end ? top->end : top->next);
    merge_paths(top);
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
    save_unset(top);
    jump_false(cond, top->end);
}

void while_end(void)
{
    jump(top->start);
    label(top->end);
    merge_paths(top);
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
    save_unset(c);
    c->start = new_label();
    c->step = new_label();
    c->end = new_label();
    label(c->start);
}

void repeat_until(void)
{
    label(top->step);
    merge_paths(top); /* continue can bypass part of the body */
}

void repeat_end(int line, Expr cond)
{
    check_condition(line, "repeat-until", cond);
    jump_false(cond, top->start);
    label(top->end);
    merge_paths(top);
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

static bool defer_read(Symbol *symbol, int line, const char *receiver,
                       const Symbol *callee, bool field)
{
    if (!top || !top->reading_step || analysis_point) return false;
    Read *read = malloc(sizeof *read);
    if (!read) {
        fputs("Out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    *read = (Read){symbol, line, receiver, callee, mark_quads().tail, field, NULL, top->reads};
    top->reads = read;
    return true;
}

bool defer_step_read(Symbol *symbol, int line)
{
    return defer_read(symbol, line, NULL, NULL, false);
}

bool defer_step_field(const char *receiver, Symbol *field, int line)
{
    return defer_read(field, line, receiver, NULL, true);
}

bool defer_step_nested(const char *receiver, Symbol *member, Symbol *field, int line)
{
    if (!defer_read(member, line, receiver, NULL, true)) return false;
    top->reads->nested_field = field;
    return true;
}

bool defer_step_global(Symbol *symbol, const Symbol *callee, int line)
{
    return defer_read(symbol, line, NULL, callee, false);
}

void for_step(int line, Expr cond)
{
    check_condition(line, "for", cond);
    save_unset(top);
    top->dead = jump_false(cond, top->end) == -1;
    jump(top->body);
    top->step_label = label(top->step);
    top->reading_step = true;
}

void for_body(void)
{
    /* Keep the step's writes separate from the first body iteration. */
    restore_unset(top);
    top->reading_step = false;
    top->step_jump = jump(top->start);
    top->body_label = label(top->body);
}

void for_end(void)
{
    bool valid = true;
    jump(top->step);
    label(top->end);
    for (Read *read = top->reads; read; read = read->next) {
        Symbol *s = read->symbol;
        analysis_point = read->point;
        int errors = semantic_count();
        if (read->nested_field) {
            check_nested_read(read->receiver, s, read->nested_field, read->line);
        } else if (read->field) {
            check_field_read(read->receiver, s, read->line);
        } else {
            check_deferred_global(s, read->callee, read->line);
        }
        if (semantic_count() != errors) valid = false;
        analysis_point = NULL;
    }
    if (!valid) discard_between(top->step_label, top->step_jump);
    merge_paths(top);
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
    save_unset(c);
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
        merge_paths(c); /* only failed tests reach the next case expression */
    }
    c->labels++;
}

void case_begin(void)
{
    new_case_body();
    top->reading_case = true;
}

void preserve_switch_selector(void)
{
    if (!top || top->kind != SWITCH || !top->reading_case) return;
    Expr *value = &top->value;
    if (!value->place || value->literal_text || value->place[0] == '$') return;
    const char *copy = new_temp();
    emit("=", value->place, NULL, copy);
    value->place = copy;
}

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
    c->reading_case = false;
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
    merge_paths(c); /* direct match or fall-through */
}

void default_label(int line)
{
    Construct *c = top;
    if (c->has_default) semantic_error(line, "more than one 'default' in a switch");
    c->has_default = true;
    new_case_body();
    label(c->body);
    merge_paths(c);
}

void switch_end(void)
{
    if (top->next) label(top->next);
    label(top->end);
    merge_paths(top);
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
