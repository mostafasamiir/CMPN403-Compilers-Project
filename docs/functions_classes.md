# Functions, Classes & Objects

**Section owner:** Ali Osama (Member 4)
**Grammar:** `src/parser.y`, section *Member 4: Functions / Classes & Objects*
**Tests:** `tests/valid/08_functions.txt`, `09_classes_objects.txt`, `tests/invalid/syntax_errors_04_functions.txt`, `syntax_errors_05_classes.txt`

This section defines function definitions, parameters, `return`, function calls, classes (attributes, methods, constructors), object creation with `new`, attribute access with `.`, and method calls. Token names come from [`tokens.md`](tokens.md).

---

## 1. Supported syntax

### Functions
```text
function int add(int a, int b) {      // return type, two parameters
    return a + b;
}
function reset() {                     // no return type: returns nothing
    total = 0;
    return;                            // return without a value
}
function Counter make(int start) {     // a class name as the return type
    return new Counter(start);
}

reset();                               // call as a statement
int x = add(1, add(2, 3)) * 2;         // calls inside expressions
```
- The return type is **optional**. There's no `void` keyword: a function without a type returns nothing.
- Parameters: none, one, or several, separated by commas. Each one is `type name`.
- The body is a normal block (`{ ... }`), so it can contain declarations, any statement, and `return`.
- `return expr;` and `return;` are statements, so they can appear anywhere in a body (inside an `if`, a loop, a `switch`).

### Classes
```text
class Counter {
    int value;                         // attribute
    int step = 1;                      // attribute with an initial value
    const int MAX = 100;               // constant attribute
    Counter next;                      // attribute of a class type

    Counter(int start) {               // constructor
        value = start;
    }

    function int get() {               // method
        return this.value;
    }
}
```
- A class has a name and a body of members in any order. The body may be empty: `class Empty { }`.
- **Attributes** use exactly the same syntax as variable declarations outside a class (`int a, b = 2;`, `const ...`).
- **Methods** use exactly the same syntax as top-level functions.
- **Constructors** (bonus) are written in C++/Java style: the class name, a parameter list and a body, with no `function` keyword and no return type. A class may have several constructors with different parameters.

### Objects
```text
Counter c = new Counter(5);            // declare and instantiate
Counter d;                             // declare only
d = new Counter();                     // instantiate later

int v = c.value;                       // read an attribute
c.value = 10;                          // modify an attribute
c.value += 2;      c.value++;          // compound assignment, ++ / --
c.next.value = 1;                      // chained access: (c.next).value

c.increment();                         // method call as a statement
int g = c.get() * 2;                   // method call inside an expression
int h = new Counter(3).get();          // call on a new object
this.value = 0;                        // `this` inside methods
```

### Where definitions may appear
| Construct | Allowed at |
|---|---|
| function | top level only |
| class | top level only |
| method, constructor, attribute | inside a class body only |

So none of these is allowed: a function inside a block, a class inside a class, or a statement (like `x = 1;` or an `if`) directly in a class body. The project document doesn't require nested functions or classes, and keeping them at the top level matches the `program` rule.

---

## 2. Grammar

```yacc
function_decl : FUNCTION type IDENTIFIER LPAREN params RPAREN block
              | FUNCTION IDENTIFIER LPAREN params RPAREN block ;
params        : %empty | param_list ;
param_list    : param | param_list COMMA param ;
param         : type IDENTIFIER ;
return_stmt   : RETURN expression SEMICOLON | RETURN SEMICOLON ;
call          : IDENTIFIER LPAREN args RPAREN ;
args          : %empty | arg_list ;
arg_list      : expression | arg_list COMMA expression ;

class_decl       : CLASS IDENTIFIER LBRACE class_body RBRACE ;
class_body       : %empty | class_body class_member ;
class_member     : var_decl SEMICOLON | function_decl | constructor_decl ;
constructor_decl : IDENTIFIER LPAREN params RPAREN block ;
object_creation  : NEW IDENTIFIER LPAREN args RPAREN ;
member_access    : primary DOT IDENTIFIER ;
method_call      : primary DOT IDENTIFIER LPAREN args RPAREN ;
```

**Result:** the whole parser builds with **0 shift/reduce and 0 reduce/reduce conflicts**.

### Why there are no conflicts
Yacc is LALR(1): when two rules start the same way, it decides using the **next token**.

| Same start | Next token decides |
|---|---|
| `function int f` vs `function f` | After `function IDENTIFIER`, `(` means no return type, and another `IDENTIFIER` means the first one was a class-name type. |
| constructor `Counter(` vs attribute `Counter next;` | After `IDENTIFIER` inside a class, `(` means constructor and `IDENTIFIER` means attribute. |
| `obj.m(...)` vs `obj.m` | After `primary DOT IDENTIFIER`, `(` means method call, anything else means member access. A member access is never followed by `(`. |
| `f(...)` vs `x` vs `x = ...` | After `IDENTIFIER`, `(` means call, `.` means member access, and `=`, `+=`, `++` etc. mean assignment. |

### Why `a.b.c` works
`member_access : primary DOT IDENTIFIER`, and `member_access` is itself a `primary` (Member 2's rule). So `a.b` becomes a primary, then `(a.b).c`. The rule is left-recursive through `primary`, which yacc handles naturally, so chains of any length work: `a.b.c.d`, `obj.get().next.value`, `new C().m()`.

### Why `obj.m() = 3;` is rejected
Member 2's `lvalue` only accepts an `IDENTIFIER` or a `member_access`, not a `method_call`. You can assign to an attribute, but not to a method's result.

---

## 3. How this section connects to the others

| Rule | Used by |
|---|---|
| `function_decl` | Member 2's `top_item` (top-level functions) and `class_member` (methods) |
| `class_decl` | Member 2's `top_item` |
| `return_stmt` | Member 3's `statement` (one line `\| return_stmt` added there with her permission) |
| `call`, `method_call` | Member 2's `primary` (in expressions) and Member 3's `statement` (`f();`, `obj.m();`) |
| `member_access` | Member 2's `primary` (read) and `lvalue` (write) |
| `object_creation` | Member 2's `primary` |
| `args` | shared by `call`, `method_call` and `object_creation` |

This section uses Member 2's `type`, `var_decl`, `expression` and `primary`, and Member 3's `block`.

The temporary stubs that Member 2's branch added for these rules have been **removed** and replaced by the real rules.

---

## 4. Tests

| File | Expected | What it checks |
|---|---|---|
| `valid/08_functions.txt` | exit 0 | typed and untyped functions, 0/1/many parameters, class types as parameter and return types, `return` with and without a value, `return` inside if/for/switch/while, recursion, calls as statements, nested calls in expressions |
| `valid/09_classes_objects.txt` | exit 0 | attributes (plain, several, initialized, const, class-typed), methods, one or more constructors, empty class, `new`, attribute read/write, `this`, `++`/`+=` on attributes, chained access, method calls on new and returned objects, objects as arguments |
| `invalid/syntax_errors_04_functions.txt` | `line 14: syntax error, unexpected ), expecting identifier`, exit 1 | a parameter without a type: `function int twice(n)` |
| `invalid/syntax_errors_05_classes.txt` | `line 16: syntax error, unexpected ;, expecting identifier`, exit 1 | `.` with no member name after it: `b.;` |

These inputs were also checked and are all rejected: `function int f( { }`, `f(int a,)`, `f(int a int b)`, a body without braces, a function with no name, a prototype `function int f();`, `f(1,)`, `f(1 2)`, `return` with no `;`, `class { }` without a name, a class without `{`, an attribute without `;`, a statement or `if` in a class body, a nested class, a constructor without a body, a method without `function`, `new A;`, `new A(;`, `new (1)`, `obj..y`, `obj.5`, `obj.;`, `obj.m(;`, `obj.m() = 3;`, and a function or class inside a block or function.

---

## 5. Phase II notes

Semantic checks that belong to this section (from the project document):
- Duplicate class declarations in the same scope, and duplicate attributes/methods inside a class.
- Use of an undeclared class (`new X()`, `X x;`) or an undeclared object.
- Access to an undeclared attribute or method (`c.nope`, `c.nope()`).
- Type compatibility when assigning to an attribute (`c.value = "text";`).
- Correct number and types of arguments when calling functions, methods and constructors.
- Extra checks: `return` outside a function, a missing or wrongly typed return value, a constructor whose name differs from its class, `this` outside a class.

Quadruples to add (sketch): `PARAM` for each argument, `CALL f, n` for calls, `RET` for return, `NEW` for object creation, and field load/store for `obj.attr`.
