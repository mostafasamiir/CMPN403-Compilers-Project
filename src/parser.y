%{    
#include <stdio.h>

extern int yylex(void);
extern int yylineno;
void yyerror(const char *message);
%}

%union {
    long integer;
    double real;
    int boolean;
    char *text;
}

/* Keep these names synchronized with docs/tokens.md and src/lexer.l. */
%token INT FLOAT_TYPE CHAR_TYPE STRING_TYPE BOOL_TYPE CONST
%token IF THEN ELSE WHILE REPEAT UNTIL FOR SWITCH CASE DEFAULT BREAK CONTINUE RETURN
%token FUNCTION CLASS NEW THIS
%token <boolean> BOOLEAN_LITERAL
%token <integer> INTEGER_LITERAL
%token <real> FLOAT_LITERAL
%token <text> CHARACTER_LITERAL STRING_LITERAL IDENTIFIER
%token INCREMENT DECREMENT
%token PLUS_ASSIGN MINUS_ASSIGN MULTIPLY_ASSIGN DIVIDE_ASSIGN MODULO_ASSIGN
%token EQUAL NOT_EQUAL LESS_EQUAL GREATER_EQUAL AND OR
%token PLUS MINUS MULTIPLY DIVIDE MODULO LESS GREATER ASSIGN NOT DOT
%token LPAREN RPAREN LBRACE RBRACE LBRACKET RBRACKET SEMICOLON COMMA COLON
%token INVALID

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
%left INCREMENT DECREMENT DOT

/* Dangling else (owner: Member 3). ELSE is listed after LOWER_THAN_ELSE,
 * so it has higher precedence: yacc shifts the ELSE, and every else goes
 * with the NEAREST if. */
%nonassoc LOWER_THAN_ELSE
%nonassoc ELSE

%start program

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
 *   var_decl, assignment  Have NO trailing SEMICOLON. Member 3's
 *                         `statement` adds it, and the `for (init; ; update)`
 *                         header reuses both without one.
 *   type                  Includes IDENTIFIER so class names work as types
 *                         (Counter c = new Counter();).
 *   lvalue                IDENTIFIER or member_access (Member 4), so
 *                         obj.attr = 5; is a valid assignment.
 *   primary               Only REFERENCES call (Member 1) and member_access,
 *                         method_call, object_creation (Member 4); those
 *                         owners write the actual rules.
 *
 * All list rules use LEFT recursion (list : item | list SEP item). Unlike
 * top-down parsers an LALR parser like yacc handles left
 * recursion natively and keeps the parse stack small.
 */

/* ---------------------------------------------------------------------
 * program : the start symbol.
 * A source file is any sequence (possibly empty) of top-level items.
 *   e.g.  int x = 1;  function int f() { ... }  class C { ... }
 * ------------------------------------------------------------------- */
program
    : %empty
    | program top_item
    ;

/* A top-level item: a statement, a function definition or a class. */
top_item
    : statement             /* Member 3 */
    | function_decl         /* Member 1 */
    | class_decl            /* Member 4 */
    ;

/* ---------------------------------------------------------------------
 * type : the five built-in types, or a class name.
 *   int  float  char  string  bool  Counter
 * A class name is just an IDENTIFIER; whether that class exists is a
 * semantic check for Phase II. There is no conflict with statements
 * that start with an IDENTIFIER (x = 1; f();): yacc tells them apart by
 * the NEXT token (IDENTIFIER here, versus = ( . ++ there).
 * ------------------------------------------------------------------- */
type
    : INT
    | FLOAT_TYPE
    | CHAR_TYPE
    | STRING_TYPE
    | BOOL_TYPE
    | IDENTIFIER            /* class name, e.g. Counter c; */
    ;

/* ---------------------------------------------------------------------
 * var_decl : variable or constant declaration (NO trailing semicolon).
 *   int a;                     single variable
 *   float x = 1.5, y, z = 2;   several, each optionally initialized
 *   const int LIMIT = 10;      constant: exactly one name, value required
 * ------------------------------------------------------------------- */
var_decl
    : type declarator_list
    | CONST type IDENTIFIER ASSIGN expression
    ;

/* Comma-separated declarators: a, b = 2, c */
declarator_list
    : declarator
    | declarator_list COMMA declarator
    ;

/* One declared name, with an optional initializer expression. */
declarator
    : IDENTIFIER
    | IDENTIFIER ASSIGN expression
    ;

/* ---------------------------------------------------------------------
 * lvalue : anything that may appear on the left of an assignment.
 *   x          plain variable
 *   obj.attr   object attribute (also this.attr, a.b.c)
 * ------------------------------------------------------------------- */
lvalue
    : IDENTIFIER
    | member_access         /* Member 4 */
    ;

/* Simple and compound assignment operators: =  +=  -=  *=  /=  %= */
assign_op
    : ASSIGN
    | PLUS_ASSIGN
    | MINUS_ASSIGN
    | MULTIPLY_ASSIGN
    | DIVIDE_ASSIGN
    | MODULO_ASSIGN
    ;

/* ---------------------------------------------------------------------
 * assignment : an assignment statement (NO trailing semicolon).
 *   x = a + 1     x += 2     obj.count *= 3     i++     i--
 * Increment/decrement are statements only (postfix), not expressions,
 * which keeps expressions free of side effects and conflict-free.
 * ------------------------------------------------------------------- */
assignment
    : lvalue assign_op expression
    | lvalue INCREMENT
    | lvalue DECREMENT
    ;

/* ---------------------------------------------------------------------
 * expression : arithmetic, relational and logical expressions.
 *
 * Written in the short, ambiguous form; every binary-operator conflict
 * is resolved by the %left/%right table at the top of the file.
 * Precedence, lowest to highest:
 *     ||   &&   == !=   < <= > >=   + -   * / %   unary ! -
 * Parentheses override precedence: (a + b) * c.
 * ------------------------------------------------------------------- */
expression
    /* logical */
    : expression OR expression
    | expression AND expression
    /* equality */
    | expression EQUAL expression
    | expression NOT_EQUAL expression
    /* relational */
    | expression LESS expression
    | expression LESS_EQUAL expression
    | expression GREATER expression
    | expression GREATER_EQUAL expression
    /* additive */
    | expression PLUS expression
    | expression MINUS expression
    /* multiplicative */
    | expression MULTIPLY expression
    | expression DIVIDE expression
    | expression MODULO expression
    /* unary */
    | NOT expression
    | MINUS expression %prec UMINUS     /* (-a) * b, not -(a * b) */
    /* grouping and operands */
    | LPAREN expression RPAREN
    | primary
    ;

/* ---------------------------------------------------------------------
 * primary : the operands of an expression.
 *   42   3.5   'c'   "text"   true   x   this
 *   f(a, b)   obj.attr   obj.m(a)   new Counter(1)
 * ------------------------------------------------------------------- */
primary
    : INTEGER_LITERAL
    | FLOAT_LITERAL
    | CHARACTER_LITERAL
    | STRING_LITERAL
    | BOOLEAN_LITERAL
    | IDENTIFIER
    | THIS
    | call                  /* Member 1: f(a, b)      */
    | member_access         /* Member 4: obj.attr     */
    | method_call           /* Member 4: obj.m(a)     */
    | object_creation       /* Member 4: new C(a)     */
    ;

/* ===================================================================== */
/* Member 3: Statements / Blocks / Control Flow                          */
/* Owner: Amira El Wakeel                                                */
/* Tests: tests/valid/04-07, tests/invalid/syntax_errors_03              */
/* ===================================================================== */
/* ---------------------------------------------------------------------
 * statement : one statement of the language.
 *   int x = 5;      x = x + 1;      f(1);      obj.m();      { ... }
 * ------------------------------------------------------------------- */
statement
    : var_decl SEMICOLON
    | assignment SEMICOLON
    | call SEMICOLON
    | method_call SEMICOLON
    | block
    | if_stmt
    | while_stmt
    | repeat_stmt
    | while_stmt
    | repeat_stmt
    | for_stmt
    | for_stmt
    | switch_stmt
    | BREAK SEMICOLON
    | CONTINUE SEMICOLON
    ;

/* ---------------------------------------------------------------------
 * statement_list : zero or more statements, one after another.
 * ------------------------------------------------------------------- */
statement_list
    : %empty
    | statement_list statement
    ;

/* ---------------------------------------------------------------------
 * block : statements inside { }. Blocks can be nested, and each block
 * is a new scope:   { int x = 1; { int y = 2; } }
 * ------------------------------------------------------------------- */
block
    : LBRACE statement_list RBRACE
    ;

/* ---------------------------------------------------------------------
 * if_stmt : if-then, and if-then-else.
 *   if (x > 0) then { y = 1; }
 *   if (x > 0) then { y = 1; } else { y = 2; }
 * %prec LOWER_THAN_ELSE fixes the dangling-else conflict (see the
 * %nonassoc lines at the top of the file).
 * ------------------------------------------------------------------- */
if_stmt
    : IF LPAREN expression RPAREN THEN statement %prec LOWER_THAN_ELSE
    | IF LPAREN expression RPAREN THEN statement ELSE statement
    ;

/* ---------------------------------------------------------------------
 * while_stmt : checks the condition BEFORE each loop.
 *   while (i < 10) { i++; }
 * ------------------------------------------------------------------- */
while_stmt
    : WHILE LPAREN expression RPAREN statement
    ;

/* ---------------------------------------------------------------------
 * repeat_stmt : runs the body first, then checks the condition AFTER;
 * it stops when the condition becomes true.
 *   repeat { i--; } until (i == 0);
 * ------------------------------------------------------------------- */
repeat_stmt
    : REPEAT statement UNTIL LPAREN expression RPAREN SEMICOLON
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
    : FOR LPAREN for_start SEMICOLON expression SEMICOLON assignment RPAREN statement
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
    : SWITCH LPAREN expression RPAREN LBRACE case_list RBRACE
    ;

/* zero or more cases, one after another */
case_list
    : %empty
    | case_list case_item
    ;

/* one "case value:" or "default:", followed by its statements */
case_item
    : CASE expression COLON statement_list
    | DEFAULT COLON statement_list
    ;

/* Member 4 owns: functions, classes, objects, and member access. */

/* ===================================================================== */
/* TEMPORARY STUBS - minimal versions of rules Member 2's section       */
/* references, so this branch builds and its tests run on their own.     */
/* MERGE RULE: when an owner's real rules arrive, DELETE the matching    */
/* stub below. Bison merges repeated rules, so a forgotten stub shows    */
/* up as reduce/reduce conflicts.                                        */
/* ===================================================================== */

function_decl                                   /* stub: Member 1 */
    : FUNCTION type IDENTIFIER LPAREN RPAREN LBRACE RBRACE
    ;

call                                            /* stub: Member 1 */
    : IDENTIFIER LPAREN args RPAREN
    ;

args                                            /* stub: Member 1 */
    : %empty
    | arg_list
    ;

arg_list                                        /* stub: Member 1 */
    : expression
    | arg_list COMMA expression
    ;

class_decl                                      /* stub: Member 4 */
    : CLASS IDENTIFIER LBRACE RBRACE
    ;

member_access                                   /* stub: Member 4 */
    : primary DOT IDENTIFIER
    ;

method_call                                     /* stub: Member 4 */
    : primary DOT IDENTIFIER LPAREN args RPAREN
    ;

object_creation                                 /* stub: Member 4 */
    : NEW IDENTIFIER LPAREN args RPAREN
    ;

%%

void yyerror(const char *message)
{
    fprintf(stderr, "line %d: %s\n", yylineno, message);
}

int main(void)
{
    return yyparse() == 0 ? 0 : 1;
}
