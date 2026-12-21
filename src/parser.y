%{
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
extern struct yy_buffer_state *yy_scan_bytes(const char *, int);
extern int yylineno;
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

extern int yylex(void);
extern int brace_depth;
extern char *yytext;
extern FILE *yyin;
extern int yylex_destroy(void);
void yyerror(const char *message);
%}

%code requires {
#include "compiler.h"
#include "semantics.h"   /* types.h: Type, Expr, Target */
#include "classes.h"     /* FieldRef */
#include "control.h"     /* blocks, scopes and control flow */
}

%code {
/* Type of the declaration being read, for each name in `int a, b = 2;`
 * (set in var_decl before its declarators are reduced). */
static Type declaring;
}

%locations

/* Error messages name the unexpected token and the tokens that were
 * expected, e.g.  line 13: syntax error, unexpected {, expecting then
 * The quoted string after each token name below is the text shown for
 * it in these messages. */
%define parse.error verbose

%union {
    long integer;
    double real;
    int boolean;
    char *text;
    Type type;              /* type                          */
    Expr expr;              /* expression, primary, ...      */
    Target target;          /* lvalue                        */
    QuadMark mark;
    FieldRef field;         /* member_access                 */
    int count;              /* args, arg_list: how many      */
    const char *op;         /* assign_op: "=", "+=", ...     */
}

%type <type> type
%type <expr> expression primary call method_call object_creation
%type <field> member_access
%type <count> args arg_list
%type <target> lvalue
%type <op> assign_op
%type <mark> rhs_start
%destructor { discard_quads_since($$); } rhs_start

/* Keep these names synchronized with docs/tokens.md and src/lexer.l. */
%token INT "int" FLOAT_TYPE "float" CHAR_TYPE "char" STRING_TYPE "string"
%token BOOL_TYPE "bool" CONST "const"
%token IF "if" THEN "then" ELSE "else" WHILE "while" REPEAT "repeat"
%token UNTIL "until" FOR "for" SWITCH "switch" CASE "case" DEFAULT "default"
%token BREAK "break" CONTINUE "continue" RETURN "return"
%token FUNCTION "function" CLASS "class" NEW "new" THIS "this"
%token <boolean> BOOLEAN_LITERAL "boolean literal"
%token <integer> INTEGER_LITERAL "integer literal"
%token <real> FLOAT_LITERAL "float literal"
%token <text> CHARACTER_LITERAL "character literal"
%token <text> STRING_LITERAL "string literal"
%token <text> IDENTIFIER "identifier"
%token INCREMENT "++" DECREMENT "--"
%token PLUS_ASSIGN "+=" MINUS_ASSIGN "-=" MULTIPLY_ASSIGN "*="
%token DIVIDE_ASSIGN "/=" MODULO_ASSIGN "%="
%token EQUAL "==" NOT_EQUAL "!=" LESS_EQUAL "<=" GREATER_EQUAL ">="
%token AND "&&" OR "||"
%token PLUS "+" MINUS "-" MULTIPLY "*" DIVIDE "/" MODULO "%"
%token LESS "<" GREATER ">" ASSIGN "=" NOT "!" DOT "."
%token LPAREN "(" RPAREN ")" LBRACE "{" RBRACE "}" LBRACKET "[" RBRACKET "]"
%token SEMICOLON ";" COMMA "," COLON ":"
%token INVALID "invalid token"

/*
 * Operator precedence and associativity (owner: Member 2).
 *
 * The `expression` grammar below is deliberately ambiguous (e.g. 2 + 3 * 4
 * has two parse trees). Instead of rewriting it into expr/term/factor
 * levels, yacc resolves each shift/reduce conflict with this table :
 *
 *   - Lines are listed from LOWEST to HIGHEST precedence; an operator on a
 *     later line binds tighter.  So 2 + 3 * 4 parses as 2 + (3 * 4).
 *   - %left  : a - b - c  ==  (a - b) - c
 *     %right : groups to the right (used for unary operators).
 *   - UMINUS is a pseudo-token with no lexer rule. The unary-minus
 *     production borrows its precedence with `%prec UMINUS`, so that
 *     -a * b parses as (-a) * b, not -(a * b).
 *
 * Assignment is a statement (not an expression) in this language, so the
 * ASSIGN line never takes part in a conflict; it is kept for Phase II.
 */
%right ASSIGN PLUS_ASSIGN MINUS_ASSIGN MULTIPLY_ASSIGN DIVIDE_ASSIGN MODULO_ASSIGN
%left OR
%left AND
%left EQUAL NOT_EQUAL
%left LESS LESS_EQUAL GREATER GREATER_EQUAL
%left PLUS MINUS
%left MULTIPLY DIVIDE MODULO
%right NOT UMINUS
/* ++, -- and . never compete with another operator in this grammar
 * (++/-- are statements, . is always followed by a name), so this line
 * resolves nothing today; it documents that they bind tightest. */
%left INCREMENT DECREMENT DOT

/* Dangling else (owner: Member 3). ELSE is listed after LOWER_THAN_ELSE,
 * so it has higher precedence: yacc shifts the ELSE, and every else goes
 * with the NEAREST if. */
%nonassoc LOWER_THAN_ELSE
%nonassoc ELSE

%start translation_unit

%%

/* ===================================================================== */
/* Member 2: Program / Declarations / Expressions / Precedence           */
/* Owner: Mostafa Samir                                                  */
/* Docs:  docs/declarations_expressions.md                               */
/* Tests: tests/valid/01-03, tests/invalid/syntax_errors_01-02           */
/* ===================================================================== */
/*
 * INTERFACE CONTRACT - other sections depend on these names and shapes:
 *
 *   var_decl, assignment  Have NO trailing SEMICOLON. The rules that use
 *                         them add it (top_item, declaration_list,
 *                         class_member, statement), and the
 *                         `for (start; cond; step)` header reuses both
 *                         without one.
 *   type                  Includes IDENTIFIER so class names work as types
 *                         (Counter c = new Counter();).
 *   lvalue                IDENTIFIER or member_access (Member 4), so
 *                         obj.attr = 5; is a valid assignment.
 *   primary               Only REFERENCES call (Member 4) and member_access,
 *                         method_call, object_creation (Member 4); those
 *                         owners write the actual rules.
 *
 * All list rules use LEFT recursion (list : item | list SEP item). Unlike
 * top-down parsers, an LALR parser like yacc handles left
 * recursion natively and keeps the parse stack small.
 */

/* ---------------------------------------------------------------------
 * translation_unit : the start symbol, the whole source file.
 * Once every item is read, warn about variables that are never read.
 * ------------------------------------------------------------------- */
translation_unit
    : program               { if (!collecting) report_unused(); }
    ;

/* ---------------------------------------------------------------------
 * program : any sequence (possibly empty) of top-level items.
 *   e.g.  int x = 1;  function int f() { ... }  class C { ... }
 * ------------------------------------------------------------------- */
program
    : %empty
    | program top_item
    ;

/* A top-level item: a declaration, a statement, a function definition
 * or a class. */
top_item
    : var_decl SEMICOLON    /* global declaration */
    | error recovery_boundary
      {
          /* Keep discarding nested statements until the outer block closes. */
          if (brace_depth > 0) YYERROR;
          reset_control();     /* close scopes and constructs left open */
          classes_recover();   /* forget the discarded function or class */
          yyerrok;
      }
    | statement             /* Member 3 */
    | function_decl         /* Member 4 */
    | class_decl            /* Member 4 */
    ;

recovery_boundary
    : SEMICOLON
    | RBRACE
    ;

/* ---------------------------------------------------------------------
 * type : the five built-in types, or a class name.
 *   int  float  char  string  bool  Counter
 * A class name is just an IDENTIFIER; an unknown one is reported here.
 * There is no conflict with statements that start with an IDENTIFIER
 * (x = 1; f();): yacc tells them apart by the NEXT token (IDENTIFIER
 * here, versus = ( . ++ there).
 * ------------------------------------------------------------------- */
type
    : INT                   { $$ = type_of(TYPE_INT); }
    | FLOAT_TYPE            { $$ = type_of(TYPE_FLOAT); }
    | CHAR_TYPE             { $$ = type_of(TYPE_CHAR); }
    | STRING_TYPE           { $$ = type_of(TYPE_STRING); }
    | BOOL_TYPE             { $$ = type_of(TYPE_BOOL); }
    | IDENTIFIER            { $$ = declared_type($1, @1.first_line); }  /* Counter c; */
    ;

/* ---------------------------------------------------------------------
 * var_decl : variable or constant declaration (NO trailing semicolon).
 *   int a;                     single variable
 *   float x = 1.5, y, z = 2;   several, each optionally initialized
 *   const int LIMIT = 10;      constant: exactly one name, value required
 * ------------------------------------------------------------------- */
var_decl
    : type { declaring = $1; } declarator_list
    | CONST type IDENTIFIER ASSIGN rhs_start expression
        { if (!declare_variable($3, $2, true, &$6, @3.first_line)) discard_quads_since($5); }
    ;

/* Keep earlier declarators when only one initializer fails. The destructor
 * also discards partial expressions popped during syntax recovery. */
rhs_start
    : %empty { $$ = mark_quads(); }
    ;

/* Comma-separated declarators: a, b = 2, c */
declarator_list
    : declarator
    | declarator_list COMMA declarator
    ;

/* One declared name, with an optional initializer expression. The
 * initializer is read before the name exists, so `int x = x;` refers
 * to an outer x (or reports it undeclared). */
declarator
    : IDENTIFIER
        { declare_variable($1, declaring, false, NULL, @1.first_line); }
    | IDENTIFIER ASSIGN rhs_start expression
        { if (!declare_variable($1, declaring, false, &$4, @1.first_line)) discard_quads_since($3); }
    ;

/* ---------------------------------------------------------------------
 * lvalue : anything that may appear on the left of an assignment.
 *   x          plain variable
 *   obj.attr   object attribute (also this.attr, a.b.c)
 * ------------------------------------------------------------------- */
lvalue
    : IDENTIFIER            { $$ = write_target($1, @1.first_line); }
    | member_access         { $$ = field_target($1, @1.first_line); }
    ;

/* Simple and compound assignment operators: =  +=  -=  *=  /=  %= */
assign_op
    : ASSIGN                { $$ = "="; }
    | PLUS_ASSIGN           { $$ = "+="; }
    | MINUS_ASSIGN          { $$ = "-="; }
    | MULTIPLY_ASSIGN       { $$ = "*="; }
    | DIVIDE_ASSIGN         { $$ = "/="; }
    | MODULO_ASSIGN         { $$ = "%="; }
    ;

/* ---------------------------------------------------------------------
 * assignment : an assignment statement (NO trailing semicolon).
 *   x = a + 1     x += 2     obj.count *= 3     i++     i--
 * Increment/decrement are statements only (postfix), not expressions,
 * which keeps expressions free of side effects and conflict-free.
 * ------------------------------------------------------------------- */
assignment
    : lvalue assign_op rhs_start expression
        { if (!assign(@2.first_line, $1, $2, $4)) discard_quads_since($3); }
    | lvalue INCREMENT              { update(@2.first_line, $1, "++"); }
    | lvalue DECREMENT              { update(@2.first_line, $1, "--"); }
    ;

/* ---------------------------------------------------------------------
 * expression : arithmetic, relational and logical expressions.
 *
 * Written in the short, ambiguous form; every binary-operator conflict
 * is resolved by the %left/%right table at the top of the file.
 * Precedence, lowest to highest:
 *     ||   &&   == !=   < <= > >=   + -   * / %   unary ! -
 * Parentheses override precedence: (a + b) * c.
 *
 * Each operator is type-checked and emitted into a new temporary when
 * it is reduced, so the quadruples come out in precedence order:
 *   x = a + b * c   ->   (*, b, c, $t1)  (+, a, $t1, $t2)  (=, $t2, -, x)
 * ------------------------------------------------------------------- */
expression
    /* logical */
    : expression OR expression      { $$ = binary_expr(@2.first_line, "||", $1, $3); }
    | expression AND expression     { $$ = binary_expr(@2.first_line, "&&", $1, $3); }
    /* equality */
    | expression EQUAL expression   { $$ = binary_expr(@2.first_line, "==", $1, $3); }
    | expression NOT_EQUAL expression
                                    { $$ = binary_expr(@2.first_line, "!=", $1, $3); }
    /* relational */
    | expression LESS expression    { $$ = binary_expr(@2.first_line, "<", $1, $3); }
    | expression LESS_EQUAL expression
                                    { $$ = binary_expr(@2.first_line, "<=", $1, $3); }
    | expression GREATER expression { $$ = binary_expr(@2.first_line, ">", $1, $3); }
    | expression GREATER_EQUAL expression
                                    { $$ = binary_expr(@2.first_line, ">=", $1, $3); }
    /* additive */
    | expression PLUS expression    { $$ = binary_expr(@2.first_line, "+", $1, $3); }
    | expression MINUS expression   { $$ = binary_expr(@2.first_line, "-", $1, $3); }
    /* multiplicative */
    | expression MULTIPLY expression
                                    { $$ = binary_expr(@2.first_line, "*", $1, $3); }
    | expression DIVIDE expression  { $$ = binary_expr(@2.first_line, "/", $1, $3); }
    | expression MODULO expression  { $$ = binary_expr(@2.first_line, "%", $1, $3); }
    /* unary */
    | NOT expression                { $$ = unary_expr(@1.first_line, "!", $2); }
    | MINUS expression %prec UMINUS /* (-a) * b, not -(a * b) */
                                    { $$ = unary_expr(@1.first_line, "-", $2); }
    /* grouping and operands */
    | LPAREN expression RPAREN      { $$ = $2; }
    | primary
    ;

/* ---------------------------------------------------------------------
 * primary : the operands of an expression.
 *   42   3.5   'c'   "text"   true   x   this
 *   f(a, b)   obj.attr   obj.m(a)   new Counter(1)
 * Reading a name marks it used and requires it to have a value.
 * ------------------------------------------------------------------- */
primary
    : INTEGER_LITERAL       { $$ = int_literal($1); }
    | FLOAT_LITERAL         { $$ = float_literal($1); }
    | CHARACTER_LITERAL     { $$ = literal(TYPE_CHAR, $1); }
    | STRING_LITERAL        { $$ = literal(TYPE_STRING, $1); }
    | BOOLEAN_LITERAL       { $$ = literal(TYPE_BOOL, $1 ? "true" : "false"); }
    | IDENTIFIER            { $$ = read_variable($1, @1.first_line); }
    | THIS                  { $$ = this_expr(@1.first_line); }
    | call                  /* Member 4: f(a, b)      */
    | member_access         { $$ = field_load($1); }  /* Member 4: obj.attr */
    | method_call           /* Member 4: obj.m(a)     */
    | object_creation       /* Member 4: new C(a)     */
    ;

/* ===================================================================== */
/* Member 3: Statements / Blocks / Control Flow                          */
/* Owner: Amira El Wakeel                                                */
/* Docs:  docs/control_flow_blocks.md                                    */
/* Tests: tests/valid/04-07, tests/invalid/syntax_errors_03, 08          */
/* ===================================================================== */

/* ---------------------------------------------------------------------
 * statement : one statement of the language.
 *   x = x + 1;      f(1);      obj.m();      { ... }      if, loops ...
 * Declarations are NOT statements: inside a block they may only come at
 * the start (see block), and at the top level they are a top_item.
 * ------------------------------------------------------------------- */
statement
    : assignment SEMICOLON
    | call SEMICOLON
    | method_call SEMICOLON
    | block
    | if_stmt
    | while_stmt
    | repeat_stmt
    | for_stmt
    | switch_stmt
    | BREAK SEMICOLON       { break_statement(@1.first_line); }
    | CONTINUE SEMICOLON    { continue_statement(@1.first_line); }
    | return_stmt           /* added by Member 4: return x;  return; */
    ;

/* ---------------------------------------------------------------------
 * statement_list : one or more statements, one after another.
 * ------------------------------------------------------------------- */
statement_list
    : statement
    | statement_list statement
    ;

/* ---------------------------------------------------------------------
 * declaration_list : one or more declarations, one after another.
 *   int x = 1;  float y;  const int MAX = 5;
 * ------------------------------------------------------------------- */
declaration_list
    : var_decl SEMICOLON
    | declaration_list var_decl SEMICOLON
    ;

/* ---------------------------------------------------------------------
 * block : { declarations first, then statements }.
 * Blocks can be nested, and each block is a new scope.
 *   { }                                  empty block
 *   { int x = 1; }                       declarations only
 *   { x = 2; }                           statements only
 *   { int x = 1; x = x + 1; { int y; } } declarations, then statements
 * A declaration AFTER a statement is a syntax error:
 *   { x = 1; int y = 2; }
 * Both lists are one-or-more (not empty) so yacc never has to guess
 * where the declarations end: with an empty list, `{ Counter c; }` and
 * `{ c = 1; }` would give a shift/reduce conflict on the IDENTIFIER.
 * ------------------------------------------------------------------- */
block
    : block_open RBRACE                                  { close_block(); }
    | block_open declaration_list RBRACE                 { close_block(); }
    | block_open statement_list RBRACE                   { close_block(); }
    | block_open declaration_list statement_list RBRACE  { close_block(); }
    ;

/* The `{` of a block: open its scope before anything inside is read. */
block_open
    : LBRACE                { open_block(); }
    ;

/* ---------------------------------------------------------------------
 * if_stmt : if-then, and if-then-else.
 *   if (x > 0) then { y = 1; }
 *   if (x > 0) then { y = 1; } else { y = 2; }
 * %prec LOWER_THAN_ELSE fixes the dangling-else conflict (see the
 * %nonassoc lines at the top of the file).
 * ------------------------------------------------------------------- */
if_stmt
    : if_head statement %prec LOWER_THAN_ELSE        { if_end(); }
    | if_head statement ELSE { if_else(); } statement { if_end(); }
    ;

/* `if (cond) then`: test the condition before the then-part is read. */
if_head
    : IF LPAREN expression RPAREN THEN   { if_test(@3.first_line, $3); }
    ;

/* ---------------------------------------------------------------------
 * while_stmt : checks the condition BEFORE each loop.
 *   while (i < 10) { i++; }
 * ------------------------------------------------------------------- */
while_stmt
    : WHILE                         { while_begin(); }
      LPAREN expression RPAREN      { while_test(@4.first_line, $4); }
      statement                     { while_end(); }
    ;

/* ---------------------------------------------------------------------
 * repeat_stmt : runs the body first, then checks the condition AFTER;
 * it stops when the condition becomes true.
 *   repeat { i--; } until (i == 0);
 * ------------------------------------------------------------------- */
repeat_stmt
    : REPEAT                        { repeat_begin(); }
      statement
      UNTIL                         { repeat_until(); }
      LPAREN expression RPAREN SEMICOLON
                                    { repeat_end(@7.first_line, $7); }
    ;

/* ---------------------------------------------------------------------
 * for_stmt : for (start; condition; step) body
 *   for (int i = 0; i < 10; i++) { sum += i; }
 *   for (i = 0; i < 10; i += 2) { sum += i; }
 * The start part is a declaration or an assignment, and the step part
 * is an assignment. They reuse Member 2's var_decl and assignment
 * rules, which have no semicolon of their own.
 * ------------------------------------------------------------------- */
for_stmt
    : FOR LPAREN                    { for_begin(); }
      for_start SEMICOLON           { for_condition(); }
      expression SEMICOLON          { for_step(@7.first_line, $7); }
      assignment RPAREN             { for_body(); }
      statement                     { for_end(); }
    ;

for_start
    : var_decl
    | assignment
    ;

/* ---------------------------------------------------------------------
 * switch_stmt : chooses a case by the value of an expression.
 *   switch (x) {
 *       case 1:  y = 10; break;
 *       case 2:  y = 20; break;
 *       default: y = 0;
 *   }
 * ------------------------------------------------------------------- */
switch_stmt
    : SWITCH LPAREN expression RPAREN   { switch_begin(@3.first_line, $3); }
      LBRACE case_list RBRACE           { switch_end(); }
    ;

/* zero or more cases, one after another */
case_list
    : %empty
    | case_list case_item
    ;

/* one "case value:" or "default:", followed by its statements
 * (a case may have no statements:  case 3: case 4: x = 1; break;) */
case_item
    : case_label
    | case_label statement_list
    ;

/* "case value:" (tests the value) or "default:" (no test) */
case_label
    : CASE                  { case_begin(); }
      expression COLON      { case_test(@3.first_line, $3); }
    | DEFAULT COLON         { default_label(@1.first_line); }
    ;

/* ===================================================================== */
/* Member 4: Functions / Classes & Objects                               */
/* Owner: Ali Osama                                                      */
/* Docs:  docs/functions_classes.md                                      */
/* Tests: tests/valid/08-09, tests/invalid/syntax_errors_04-05           */
/* ===================================================================== */
/*
 * INTERFACE CONTRACT - names other sections use:
 *
 *   function_decl     Member 2's top_item (top-level functions) and
 *                     class_member below (methods).
 *   return_stmt       Member 3's statement. It ends with its own SEMICOLON.
 *   call, args        Member 2's primary and Member 3's statement (f(1);).
 *   class_decl        Member 2's top_item (classes are top level only).
 *   member_access     Member 2's primary (read) and lvalue (assign).
 *   method_call       Member 2's primary and Member 3's statement.
 *   object_creation   Member 2's primary: new Counter(1).
 *
 * Function and class definitions are allowed only at the top level, and
 * methods and constructors only inside a class. Whether a returned type
 * matches, a constructor name matches its class, or a called function
 * exists are semantic checks for Phase II, not grammar rules.
 */

/* =========================== FUNCTIONS =============================== */

/* ---------------------------------------------------------------------
 * function_decl : a function definition (also used for class methods).
 *   function int add(int a, int b) { return a + b; }    with return type
 *   function reset() { count = 0; }                     returns nothing
 * The return type is optional: there is no `void` keyword. After
 * FUNCTION IDENTIFIER, yacc looks at the NEXT token: `(` means the
 * IDENTIFIER is the function name (no type); another IDENTIFIER means it
 * was a class-name type (function Counter make() {...}). No conflict.
 * The body is Member 3's `block`, so it may contain any statement.
 * ------------------------------------------------------------------- */
function_decl
    : FUNCTION type IDENTIFIER LPAREN
        { begin_function($3, $2, @3.first_line); }
      params RPAREN { end_parameters(); } block { end_function(); }
    | FUNCTION IDENTIFIER LPAREN
        { begin_function($2, type_of(TYPE_VOID), @2.first_line); }
      params RPAREN { end_parameters(); } block { end_function(); }
    ;

/* params : an empty parameter list, or one or more parameters. */
params
    : %empty
    | param_list
    ;

/* Comma-separated parameters: int a, float b, Counter c */
param_list
    : param
    | param_list COMMA param
    ;

/* One parameter: a type and a name. */
param
    : type IDENTIFIER       { declare_parameter($1, $2, @2.first_line); }
    ;

/* ---------------------------------------------------------------------
 * return_stmt : leaves the current function.
 *   return a + b;      return with a value
 *   return;            return without a value
 * It is a statement (plugged into Member 3's `statement`) so it may
 * appear anywhere in a body, e.g. inside an if. "return outside a
 * function" is a semantic check for Phase II.
 * ------------------------------------------------------------------- */
return_stmt
    : RETURN expression SEMICOLON   { return_value($2, @1.first_line); }
    | RETURN SEMICOLON              { return_nothing(@1.first_line); }
    ;

/* ---------------------------------------------------------------------
 * call : calling a function by name.
 *   add(1, 2)      reset()      max(f(x), y + 1)
 * Used inside expressions (Member 2's primary) and as a statement
 * (Member 3's `call SEMICOLON`).
 * ------------------------------------------------------------------- */
call
    : IDENTIFIER LPAREN args RPAREN
        { $$ = call_function($1, $3, @1.first_line); }
    ;

/* args : zero or more arguments. Shared by call, method_call and
 * object_creation. */
args
    : %empty                { $$ = 0; }
    | arg_list
    ;

/* Comma-separated argument expressions: a, b + 1, f(c) */
arg_list
    : expression                    { arg_push($1); $$ = 1; }
    | arg_list COMMA expression     { arg_push($3); $$ = $1 + 1; }
    ;

/* ======================== CLASSES & OBJECTS ========================== */

/* ---------------------------------------------------------------------
 * class_decl : a class with a name and a body of members.
 *   class Counter {
 *       int value = 0;                              attribute
 *       Counter(int start) { value = start; }       constructor
 *       function int get() { return this.value; }   method
 *   }
 * ------------------------------------------------------------------- */
class_decl
    : CLASS IDENTIFIER LBRACE { begin_class($2, @2.first_line); }
      class_body RBRACE       { end_class(); }
    ;

/* Zero or more members, in any order (an empty class is allowed). */
class_body
    : %empty
    | class_body class_member
    ;

/* ---------------------------------------------------------------------
 * class_member : one member of a class.
 *   attribute    reuses Member 2's var_decl, so `int a, b = 2;` and
 *                `const int MAX = 5;` work exactly as outside a class.
 *   method       the same syntax as a top-level function.
 *   constructor  see constructor_decl.
 * ------------------------------------------------------------------- */
class_member
    : var_decl SEMICOLON        /* attribute   */
        { note_attributes(); }
    | function_decl             /* method      */
    | constructor_decl          /* constructor */
    ;

/* ---------------------------------------------------------------------
 * constructor_decl : [bonus] initializes a new object (C++/Java style).
 *   Counter(int start) { value = start; }
 * The class name, a parameter list and a body: no FUNCTION keyword and
 * no return type. It is run by `new Counter(5)`.
 * An attribute with a class type also starts with an IDENTIFIER
 * (Counter next;). yacc tells them apart by the NEXT token: `(` means a
 * constructor, another IDENTIFIER means an attribute. No conflict.
 * That the name equals the class name is checked in Phase II.
 * ------------------------------------------------------------------- */
constructor_decl
    : IDENTIFIER LPAREN { begin_constructor($1, @1.first_line); }
      params RPAREN { end_parameters(); } block { end_function(); }
    ;

/* ---------------------------------------------------------------------
 * object_creation : creates an object of a class.
 *   new Counter()      new Counter(5)      new Point(x + 1, y)
 * It is an expression (Member 2's primary), so it is used in
 * declarations, assignments and arguments:
 *   Counter c = new Counter(5);     c = new Counter();
 * ------------------------------------------------------------------- */
object_creation
    : NEW IDENTIFIER LPAREN args RPAREN
        { $$ = new_object($2, $4, @2.first_line); }
    ;

/* ---------------------------------------------------------------------
 * member_access : reads or assigns an attribute with the dot operator.
 *   obj.value      this.value      a.b.c      obj.get().value
 * The left side is any `primary`, so accesses chain to the LEFT:
 * a.b.c is (a.b).c. The same rule is an lvalue in Member 2's
 * assignment, so `obj.value = 4;` and `this.count++;` are valid.
 * ------------------------------------------------------------------- */
member_access
    : primary DOT IDENTIFIER
        { $$ = resolve_field($1, $3, @3.first_line); }
    ;

/* ---------------------------------------------------------------------
 * method_call : calls a method through an object.
 *   obj.get()      obj.add(1, 2)      this.reset()      a.b.m(x)
 * After `primary DOT IDENTIFIER`, a `(` means a method call; anything
 * else means a member_access. A member_access is never followed by `(`,
 * so there is no conflict.
 * ------------------------------------------------------------------- */
method_call
    : primary DOT IDENTIFIER LPAREN args RPAREN
        { $$ = call_method($1, $3, $5, @3.first_line); }
    ;

%%

void yyerror(const char *message)
{
    /* The lexer already explained an INVALID token. */
    if (yychar == INVALID)
        return;

    /* For names and literals, also show the text that was found. */
    if (yychar == IDENTIFIER || yychar == INTEGER_LITERAL
        || yychar == FLOAT_LITERAL || yychar == CHARACTER_LITERAL
        || yychar == STRING_LITERAL || yychar == BOOLEAN_LITERAL) {
        char detailed[256];
        snprintf(detailed, sizeof detailed, "%s (near '%s')", message, yytext);
        syntax_error(yylloc.first_line, detailed);
    } else {
        syntax_error(yylloc.first_line, message);
    }
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [source-file]\n", argv[0]);
        return 2;
    }
    if (argc == 2) {
        yyin = fopen(argv[1], "rb");
        if (!yyin) {
            perror(argv[1]);
            return 2;
        }
    }
#ifdef _WIN32
    else if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        /* Windows text streams treat Ctrl-Z as EOF, silently truncating
         * source sent through a pipe (including by the desktop GUI). */
        perror("stdin");
        return 2;
    }
#endif

    /* Replay identical bytes for files and non-seekable editor pipes. */
    FILE *input = argc == 2 ? yyin : stdin;
    size_t length = 0, capacity = 8192;
    char *source = malloc(capacity);
    while (source) {
        length += fread(source + length, 1, capacity - length, input);
        if (length < capacity) break;
        if (capacity > (INT_MAX - 2) / 2) {
            free(source);
            source = NULL;
            break;
        }
        capacity *= 2;
        char *grown = realloc(source, capacity);
        if (!grown) free(source);
        source = grown;
    }
    if (!source || ferror(input)) {
        fputs("Unable to buffer source input\n", stderr);
        free(source);
        if (argc == 2) fclose(input);
        return 2;
    }
    if (argc == 2) fclose(input);
    collecting = true;
    do {
        yy_scan_bytes(source, (int)length);
        yyparse();
        reset_control();
        classes_cleanup();
        yylex_destroy();
        yylineno = 1;
        brace_depth = 0;
        yylloc = (YYLTYPE){1, 1, 1, 1};
    } while (finish_collection());
    yy_scan_bytes(source, (int)length);
    free(source);
    int status = yyparse();
    reset_control();
    classes_recover();
    /* Recovery can finish parsing even when the input was invalid. */
    int failed = status || syntax_count() || semantic_count();
    print_report(stdout);
    classes_cleanup();
    yylex_destroy();
    compiler_cleanup();
    return failed ? 1 : 0;
}
