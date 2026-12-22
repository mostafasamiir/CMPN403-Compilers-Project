#ifndef CONTROL_H
#define CONTROL_H

/*
 * Blocks, scopes and control flow (owner: Amira).
 * The grammar actions in Member 3's section of parser.y call these, so
 * each rule only says WHERE code goes; the code itself is here.
 * Quadruples emitted here are listed in docs/control_flow_blocks.md.
 *
 *   (LABEL, -, -, $L1)      a place that jumps can go to
 *   (JMP, -, -, $L1)        always jump to $L1
 *   (JF, cond, -, $L1)      jump to $L1 if cond is false
 */

#include "semantics.h"   /* Expr, binary_expr */

/* ---- Blocks and scopes ------------------------------------------ */
/* `{` opens a new scope and `}` closes it. */
void open_block(void);
void close_block(void);

/* For Member 4: call this just before a function or constructor body
 * (after entering the parameter scope). The body's `{` then reuses the
 * parameter scope instead of opening a new one, so a local variable
 * with the same name as a parameter is reported as a duplicate. */
void use_scope_for_body(void);

/* After a syntax error is recovered at the top level: close every open
 * scope and forget every unfinished if, loop and switch. */
void reset_control(void);

bool can_fall_through(const Quad *entry);
const Quad **reaching_instances(const Quad *entry, const char *place, size_t *count);
bool definite_alias(const Quad *entry, const char *left, const char *right);
const Quad **reaching_path_instances(const Quad *entry, const char *place, const MemberPath *path, size_t *count);
bool path_field_missing(const Quad *entry, const char *place, const MemberPath *path,
                        const Quad *instance, const Symbol *field);
const Quad **reaching_member_instances(const Quad *entry, const char *place, Symbol *member, size_t *count);
bool member_field_missing(const Quad *entry, const char *place, Symbol *member,
                          const Quad *instance, const Symbol *field);
bool instance_field_missing(const Quad *entry, const char *place, const Quad *instance, const Symbol *field);
bool binding_written(const Quad *entry, const Quad *instance, const Symbol *field, bool include_returns);
/* Update initialization flags for bindings unset on entry. Function
 * summaries count returns as exits, ordinary joins exclude them. */
void definite_writes(const Quad *entry, Symbol **unset, size_t count, bool include_returns);
bool defer_step_read(Symbol *symbol, int line);
bool defer_step_field(const char *receiver, Symbol *field, int line);
bool defer_step_nested(const char *receiver, const MemberPath *path, Symbol *field, int line);
bool defer_step_global(Symbol *symbol, const Symbol *callee, int line);
extern const Quad *analysis_point;

/* ---- if-then-else ----------------------------------------------- */
void if_test(int line, Expr cond);   /* after `if (cond) then` */
void if_else(void);                  /* at `else`              */
void if_end(void);                   /* after the whole if     */

/* ---- while ------------------------------------------------------ */
void while_begin(void);              /* at `while`             */
void while_test(int line, Expr cond);/* after `(cond)`         */
void while_end(void);                /* after the body         */

/* ---- repeat-until ----------------------------------------------- */
void repeat_begin(void);             /* at `repeat`            */
void repeat_until(void);             /* at `until`             */
void repeat_end(int line, Expr cond);/* after `(cond);`        */

/* ---- for -------------------------------------------------------- */
void for_begin(void);                /* after `for (`          */
void for_condition(void);            /* before the condition   */
void for_step(int line, Expr cond);  /* after the condition    */
void for_body(void);                 /* after the step, at `)` */
void for_end(void);                  /* after the body         */

/* ---- switch ----------------------------------------------------- */
void switch_begin(int line, Expr value);
void preserve_switch_selector(void);
void case_begin(void);               /* at `case`              */
void case_test(int line, Expr value);/* after `case value:`    */
void default_label(int line);        /* at `default:`          */
void switch_end(void);               /* at the closing `}`     */

/* ---- break and continue ----------------------------------------- */
void break_statement(int line);
void continue_statement(int line);

#endif
