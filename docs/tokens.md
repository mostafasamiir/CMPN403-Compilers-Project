# Token Reference

Phase II keeps the Phase I token names. The names in the **Bison token** column are the names returned by `src/lexer.l` and declared in `src/parser.y`.

## Keywords

| Source text | Bison token | Meaning |
|---|---|---|
| `int` | `INT` | Integer type |
| `float` | `FLOAT_TYPE` | Floating-point type |
| `char` | `CHAR_TYPE` | Character type |
| `string` | `STRING_TYPE` | String type |
| `bool` | `BOOL_TYPE` | Boolean type |
| `const` | `CONST` | Constant declaration modifier |
| `if`, `then`, `else` | `IF`, `THEN`, `ELSE` | Conditional statement |
| `while` | `WHILE` | Pre-test loop |
| `repeat`, `until` | `REPEAT`, `UNTIL` | Post-test loop |
| `for` | `FOR` | Counted loop |
| `switch`, `case`, `default` | `SWITCH`, `CASE`, `DEFAULT` | Multiway selection |
| `break`, `continue`, `return` | `BREAK`, `CONTINUE`, `RETURN` | Control transfer |
| `function` | `FUNCTION` | Function declaration |
| `class` | `CLASS` | Class declaration |
| `new` | `NEW` | Object construction |
| `this` | `THIS` | Current object reference |
| `true`, `false` | `BOOLEAN_LITERAL` | Boolean literal (carries a boolean value) |

## Names and literals

| Source form | Bison token | Value returned |
|---|---|---|
| Identifier: starts with an ASCII letter or `_`, then letters, digits, or `_` | `IDENTIFIER` | `char *` lexeme |
| Whole decimal number, e.g. `42` | `INTEGER_LITERAL` | `long` |
| Decimal or exponent number, e.g. `3.5`, `.25`, `2e4` | `FLOAT_LITERAL` | `double` |
| Single quoted character, e.g. `'x'`, `'\n'` | `CHARACTER_LITERAL` | `char *` source lexeme |
| Double quoted string, e.g. `"hello"`, `"a\tb"` | `STRING_LITERAL` | `char *` source lexeme |

The lexer recognizes the escapes `\\`, `\"`, `\'`, `\n`, `\r`, `\t`, `\0`, and `\xHH` (two hexadecimal digits). Literal lexemes are retained as written; escape decoding is a later semantic/code-generation concern.

## Operators

| Source text | Bison token | Use |
|---|---|---|
| `+`, `-`, `*`, `/`, `%` | `PLUS`, `MINUS`, `MULTIPLY`, `DIVIDE`, `MODULO` | Arithmetic |
| `==`, `!=`, `<`, `<=`, `>`, `>=` | `EQUAL`, `NOT_EQUAL`, `LESS`, `LESS_EQUAL`, `GREATER`, `GREATER_EQUAL` | Comparison |
| `&&`, `||`, `!` | `AND`, `OR`, `NOT` | Logical operations |
| `=` | `ASSIGN` | Assignment |
| `+=`, `-=`, `*=`, `/=`, `%=` | `PLUS_ASSIGN`, `MINUS_ASSIGN`, `MULTIPLY_ASSIGN`, `DIVIDE_ASSIGN`, `MODULO_ASSIGN` | Compound assignment |
| `++`, `--` | `INCREMENT`, `DECREMENT` | Increment/decrement |
| `.` | `DOT` | Object member access |

## Delimiters and special token

| Source text | Bison token |
|---|---|
| `(`, `)` | `LPAREN`, `RPAREN` |
| `{`, `}` | `LBRACE`, `RBRACE` |
| `[`, `]` | `LBRACKET`, `RBRACKET` (reserved: recognized by the lexer, not used by the Phase I grammar) |
| `;`, `,`, `:` | `SEMICOLON`, `COMMA`, `COLON` |
| Invalid character, invalid or unterminated string/character literal, out-of-range number, or unterminated block comment | `INVALID` |

Whitespace, `//` line comments, and `/* ... */` block comments are skipped. The lexer tracks source line numbers and reports invalid characters, invalid escape sequences in strings, unterminated strings, invalid character literals (`''`, `'ab'`, `'\q'`), unterminated character literals, integer or float literals too large to store, and unterminated block comments with their line number (for a block comment, the line where it starts). The lexer reports a malformed token once and returns `INVALID`, so the parser can recover without repeating that message.

Decimal integer tokens range from 0 to 2147483647 on both supported platforms. A minus sign is a separate unary operator.

## Class and object tokens

`CLASS` starts a class definition. `IDENTIFIER` names classes, objects, attributes and methods. Braces delimit the class body. Fields use the ordinary type and declaration tokens. `FUNCTION` introduces a method, parentheses enclose parameters or arguments, and commas separate them. `NEW` creates an instance, `THIS` denotes the current instance and `DOT` selects an attribute or method. Assignments use `ASSIGN` or a compound assignment token.

Bison locations carry the source line separately from the token value.
