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

/* Shared precedence declarations for Member 2's expression rules. */
%right ASSIGN PLUS_ASSIGN MINUS_ASSIGN MULTIPLY_ASSIGN DIVIDE_ASSIGN MODULO_ASSIGN
%left OR
%left AND
%left EQUAL NOT_EQUAL
%left LESS LESS_EQUAL GREATER GREATER_EQUAL
%left PLUS MINUS
%left MULTIPLY DIVIDE MODULO
%right NOT UMINUS
%left INCREMENT DECREMENT DOT

%start program

%%

/* Member 2: Program / Declarations / Expressions / Precedence */
program
    /* Temporary buildable rule; Member 2 replaces this with the program grammar. */
    : %empty
    ;

/* Member 2 owns: type, declarations, expression, and their productions. */

/* Member 3 owns: statement, statement_list, block, and control flow. */

/* Member 4 owns: functions, classes, objects, and member access. */

%%

void yyerror(const char *message)
{
    fprintf(stderr, "line %d: %s\n", yylineno, message);
}

int main(void)
{
    return yyparse() == 0 ? 0 : 1;
}
