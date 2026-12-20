%option noyywrap yylineno nodefault noinput nounput

%{
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.tab.h"

/* Line where the current block comment started, so an unterminated
   comment is reported where it was opened, not at the end of the file. */
static int comment_start_line = 0;

static char *copy_lexeme(const char *text, size_t length)
{
    char *copy = (char *)malloc(length + 1);
    if (copy == NULL) {
        fprintf(stderr, "line %d: out of memory while reading token\n", yylineno);
        exit(EXIT_FAILURE);
    }
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}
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
"{"             return LBRACE;
"}"             return RBRACE;
"["             return LBRACKET;
"]"             return RBRACKET;
";"             return SEMICOLON;
","             return COMMA;
:               return COLON;

{FLOAT}         {
                    errno = 0;
                    yylval.real = strtod(yytext, NULL);
                    if (errno == ERANGE && yylval.real == HUGE_VAL) {
                        fprintf(stderr, "line %d: float literal %s is out of range\n", yylineno, yytext);
                        return INVALID;
                    }
                    return FLOAT_LITERAL;
                }
{INTEGER}       {
                    errno = 0;
                    yylval.integer = strtol(yytext, NULL, 10);
                    if (errno == ERANGE) {
                        fprintf(stderr, "line %d: integer literal %s is out of range\n", yylineno, yytext);
                        return INVALID;
                    }
                    return INTEGER_LITERAL;
                }
{CHARACTER}     { yylval.text = copy_lexeme(yytext, (size_t)yyleng); return CHARACTER_LITERAL; }
\'([^\\'\n]|\\.)*\'  {
                    /* '' , 'ab' or a bad escape such as '\q' */
                    fprintf(stderr, "line %d: invalid character literal %s\n", yylineno, yytext);
                    return INVALID;
                }
\'([^\\'\n]|\\.)*  {
                    fprintf(stderr, "line %d: unterminated character literal\n", yylineno);
                    return INVALID;
                }
{STRING}        { yylval.text = copy_lexeme(yytext, (size_t)yyleng); return STRING_LITERAL; }
\"([^\\"\n]|{ESCAPE}|\\.)*\"  {
                    fprintf(stderr, "line %d: invalid escape sequence in string\n", yylineno);
                    return INVALID;
                }
\"([^\\"\n]|{ESCAPE})*  {
                    fprintf(stderr, "line %d: unterminated string\n", yylineno);
                    return INVALID;
                }
{IDENTIFIER}    { yylval.text = copy_lexeme(yytext, (size_t)yyleng); return IDENTIFIER; }

"//"[^\n]*     ;
"/*"            { comment_start_line = yylineno; BEGIN(COMMENT); }
<COMMENT>"*/"   BEGIN(INITIAL);
<COMMENT>[^*\n]+ ;
<COMMENT>"*"    ;
<COMMENT>\n     ;
<COMMENT><<EOF>> {
                    fprintf(stderr, "line %d: unterminated block comment\n", comment_start_line);
                    yylineno = comment_start_line;   /* parser error points here too */
                    BEGIN(INITIAL);
                    return INVALID;
                 }

[ \t\r\n]+     ;
.               {
                    fprintf(stderr, "line %d: invalid character '%s'\n", yylineno, yytext);
                    return INVALID;
                }

%%
