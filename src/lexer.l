%option noyywrap yylineno nodefault noinput nounput never-interactive

%{
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.tab.h"

/* Line where the current block comment started, so an unterminated
   comment is reported where it was opened, not at the end of the file. */
static int comment_start_line = 0;
int brace_depth = 0;  /* Only braces outside strings and comments count. */

#include "compiler.h"

/* Reports a bad token; `format` has one %s for the token text. */
static void token_error(const char *format)
{
    char message[160];
    snprintf(message, sizeof message, format, yytext);
    syntax_error(yylineno, message);
}

/* Bison keeps the line of each token even after reading ahead. */
#define YY_USER_ACTION yylloc.first_line = yylloc.last_line = yylineno;
%}

DIGIT       [0-9]
LETTER      [A-Za-z_]
IDENTIFIER  {LETTER}({LETTER}|{DIGIT})*
EXPONENT    ([eE][+-]?{DIGIT}+)
FLOAT       (({DIGIT}+\.{DIGIT}*|\.{DIGIT}+){EXPONENT}?|{DIGIT}+{EXPONENT})
INTEGER     {DIGIT}+
ESCAPE      \\([\\"'nrt0]|x[0-9A-Fa-f]{2})
CHARACTER   \'([^\\'\n]|{ESCAPE})\'
STRING      \"([^\\"\n]|{ESCAPE})*\"

%x COMMENT

%%

"int"           return INT;
"float"         return FLOAT_TYPE;
"char"          return CHAR_TYPE;
"string"        return STRING_TYPE;
"bool"          return BOOL_TYPE;
"const"         return CONST;

"if"            return IF;
"then"          return THEN;
"else"          return ELSE;
"while"         return WHILE;
"repeat"        return REPEAT;
"until"         return UNTIL;
"for"           return FOR;
"switch"        return SWITCH;
"case"          return CASE;
"default"       return DEFAULT;
"break"         return BREAK;
"continue"      return CONTINUE;
"return"        return RETURN;

"function"      return FUNCTION;
"class"         return CLASS;
"new"           return NEW;
"this"          return THIS;

"true"|"false"  { yylval.boolean = (yytext[0] == 't'); return BOOLEAN_LITERAL; }

"++"            return INCREMENT;
"--"            return DECREMENT;
"+="            return PLUS_ASSIGN;
"-="            return MINUS_ASSIGN;
"*="            return MULTIPLY_ASSIGN;
"/="            return DIVIDE_ASSIGN;
"%="            return MODULO_ASSIGN;
"=="            return EQUAL;
"!="            return NOT_EQUAL;
"<="            return LESS_EQUAL;
">="            return GREATER_EQUAL;
"&&"            return AND;
"||"            return OR;

"+"             return PLUS;
"-"             return MINUS;
"*"             return MULTIPLY;
"/"             return DIVIDE;
"%"             return MODULO;
"<"             return LESS;
">"             return GREATER;
"="             return ASSIGN;
"!"             return NOT;
"."             return DOT;

"("             return LPAREN;
")"             return RPAREN;
"{"             { ++brace_depth; return LBRACE; }
"}"             { if (brace_depth) --brace_depth; return RBRACE; }
"["             return LBRACKET;
"]"             return RBRACKET;
";"             return SEMICOLON;
","             return COMMA;
:               return COLON;

{FLOAT}         {
                    errno = 0;
                    yylval.real = strtod(yytext, NULL);
                    if (errno == ERANGE && yylval.real == HUGE_VAL) {
                        token_error("float literal %s is out of range");
                        return INVALID;
                    }
                    return FLOAT_LITERAL;
                }
{INTEGER}       {
                    errno = 0;
                    yylval.integer = strtol(yytext, NULL, 10);
                    if (errno == ERANGE || yylval.integer > INT32_MAX) {
                        token_error("integer literal %s is out of range");
                        return INVALID;
                    }
                    return INTEGER_LITERAL;
                }
{CHARACTER}     { yylval.text = save_text(yytext); return CHARACTER_LITERAL; }
\'([^\\'\n]|\\.)*\'  {
                    /* '' , 'ab' or a bad escape such as '\q' */
                    token_error("invalid character literal %s");
                    return INVALID;
                }
\'([^\\'\n]|\\.)*  {
                    syntax_error(yylineno, "unterminated character literal");
                    return INVALID;
                }
{STRING}        { yylval.text = save_text(yytext); return STRING_LITERAL; }
\"([^\\"\n]|{ESCAPE}|\\.)*\"  {
                    syntax_error(yylineno, "invalid escape sequence in string");
                    return INVALID;
                }
\"([^\\"\n]|{ESCAPE})*  {
                    syntax_error(yylineno, "unterminated string");
                    return INVALID;
                }
{IDENTIFIER}    { yylval.text = save_text(yytext); return IDENTIFIER; }

"//"[^\n]*     ;
"/*"            { comment_start_line = yylineno; BEGIN(COMMENT); }
<COMMENT>"*/"   BEGIN(INITIAL);
<COMMENT>[^*\n]+ ;
<COMMENT>"*"    ;
<COMMENT>\n     ;
<COMMENT><<EOF>> {
                    syntax_error(comment_start_line, "unterminated block comment");
                    yylloc.first_line = comment_start_line;
                    BEGIN(INITIAL);
                    return INVALID;
                 }

<<EOF>>         { yylloc.first_line = yylloc.last_line = yylineno; return 0; }
[ \t\r\n]+     ;
.               {
                    char message[64];
                    snprintf(message, sizeof message, "invalid character '%s'", yytext);
                    syntax_error(yylineno, message);
                    return INVALID;
                }

%%
