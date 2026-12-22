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
- A class has a name and a body of members in any order. Methods and constructors can access attributes declared later in the class. Field initializer expressions still execute in declaration order. The body may be empty: `class Empty { }`.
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
| `valid/08_functions.txt` | syntax accepted, exit 1 with seven semantic errors | typed and untyped functions, 0/1/many parameters, class types as parameter and return types, `return` with and without a value, `return` inside if/for/switch/while, recursion, calls as statements, nested calls in expressions |
| `valid/09_classes_objects.txt` | exit 0 | attributes (plain, several, initialized, const, class-typed), methods, one or more constructors, empty class, `new`, attribute read/write, `this`, `++`/`+=` on attributes, chained access, method calls on new and returned objects, objects as arguments |
| `invalid/syntax_errors_04_functions.txt` | `line 14: syntax error, unexpected ), expecting identifier`, exit 1 | a parameter without a type: `function int twice(n)` |
| `invalid/syntax_errors_05_classes.txt` | `line 16: syntax error, unexpected ;, expecting identifier`, exit 1 | `.` with no member name after it: `b.;` |

These inputs were also checked and are all rejected: `function int f( { }`, `f(int a,)`, `f(int a int b)`, a body without braces, a function with no name, a prototype `function int f();`, `f(1,)`, `f(1 2)`, `return` with no `;`, `class { }` without a name, a class without `{`, an attribute without `;`, a statement or `if` in a class body, a nested class, a constructor without a body, a method without `function`, `new A;`, `new A(;`, `new (1)`, `obj..y`, `obj.5`, `obj.;`, `obj.m(;`, `obj.m() = 3;`, and a function or class inside a block or function.

---

## 5. Phase II: semantic checks and code generation

**Code:** [`src/classes.h`](../src/classes.h), [`src/classes.c`](../src/classes.c) (the actions), `src/parser.y` (one-line calls into them)
**Tests:** [`tests/phase2/classes.c`](../tests/phase2/classes.c) (module test) and the golden tests `functions`, `function_errors`, `classes`, `class_errors`, `class_recovery` in `tests/phase2/golden/`

The grammar of section 2 is unchanged. Each rule now calls a function of `classes.c`, and uses Adam's symbol table and quadruple list ([`compiler.h`](../src/compiler.h)) and Mostafa's types and checks ([`types.md`](types.md)).

### How things are stored

| Source | Symbol | Kind | Links |
|---|---|---|---|
| `class Counter {` | `Counter` | `class` | `Members` = the scope that holds the class members |
| `int value;` in a class | `value` | `attribute` | `Owner` = the class. A `const` attribute stays `constant` so writes are rejected |
| `function int get()` in a class | `get` | `method` | `Owner` = the class, `Members` = its parameter scope, `Signature` = `()` |
| `Counter(int start)` | `new` | `constructor` | Same links as a method. Several constructors are `new`, `new#2`, `new#3` |
| `function int f(int a)` | `f` | `function` | `Members` = its parameter scope, `Signature` = `(int)` |
| a parameter | `a` | `parameter` | stored in the function's parameter scope, in order |

A constructor is stored as `new` and not under the class name. Inside a class, a symbol named like the class would hide the class, and `Counter` would stop working as a type there. `new` is a keyword, so a user name can never collide with it.

The class and function symbols are inserted before the body is read, so a function can call itself and a class can have attributes of its own type (`Counter next;`).

Closed scopes stay in the symbol table, so after a class ends its methods are still linked to it (the *Owner* column) and are found by looking in the class's member scope. They are not found by an ordinary lookup (`lookup("get")` fails outside the class).

Example (`Owner` is the class symbol's ID, `Members` the member scope's ID):

```text
class Counter {
    int value;
    Counter(int start) { value = start; }
    function int get() { return this.value; }
}
```
```text
ID Name Kind Type Scope Line Initialized Used Owner Members Signature
1 Counter class - 0 1 1 0 0 1 -
2 value attribute int 1 2 1 1 1 0 -
3 new constructor - 1 3 1 0 1 2 (int)
4 start parameter int 2 3 1 1 0 0 -
5 get method int 1 4 1 0 1 3 ()
```

Reading `this.value` sets the attribute's `Used` flag. Assignments to globals inside a function, method or constructor apply to the caller only after a successful call and only when every returning path writes the global. A discarded call leaves the caller's initialization state unchanged.

The compiler records which globals a function may read before writing them and checks those requirements at calls. Unreachable reads do not create call requirements. Declaration collection is repeated while call summaries change, so effects propagate across chains of forward calls, including methods. Field initializer effects apply when `NEW` creates an instance. Each allocation instruction has a distinct identity, which direct copies share. The compiler traces reaching assignments through the control-flow graph, checks every possible known receiver against its field defaults and writes, and excludes unreachable assignments. A field write through the current receiver is recognized even when that receiver can refer to different allocations.

Object parameters and global objects carry field read requirements and definite field writes to callers. Copies of parameters, aliases of `this`, and nested calls retain these effects. A read through one parameter may be satisfied by an earlier definite write through a different parameter when both actual arguments refer to the same tracked object. A conditional write is guaranteed only when it occurs on every exit. The compiler also tracks the possible object identities and initialized fields returned by functions and assigned to global objects, including fresh allocations and aliases. A new assignment replaces the old allocation identity while other references can still refer to the old object. Field initializers are checked in execution order, before constructors, including calls made from initializers. A constructor is checked after those initializer effects have been applied. Argument values are preserved before allocation when an initializer can invoke code that changes a binding.

The compiler also proves when two references continue to alias the same object through conditional copies. Recursive object-returning functions use the previous declaration summaries to propagate known base-case identities and initialized fields. Object-valued attributes preserve their locally known child identities, including distinct default allocations and child values assigned by constructors and methods. Reading such an attribute produces a `GETFIELD` quadruple, even for an implicit receiver. Nested field read requirements and definite writes can propagate through calls.

Calls made during field initialization check receiver read requirements at that point, even for fields that will receive defaults later. An object returned from a receiver, parameter or global object through a chain of member accesses retains the allocation identity at the call boundary. The analysis follows the complete member path through getters, assignments and calls, including replacements of intermediate objects. Nested field read, write and replacement summaries also preserve the path to the affected object. Writes through the returned reference are visible through aliases, including the original field when it still holds that object. Duplicate class recovery rejects object-valued references in the invalid class without dereferencing an absent owner.

Repeated stable Boolean bindings are analyzed together by enumerating their possible valuations. Reachability, definite initialization and alias tracing reuse these checks. A write to a binding, a control-flow cycle returning to the first test, or a call that could modify a global predicate prevents that binding from being split. To bound analysis cost, the compiler tracks member paths up to 32 components and splits up to eight stable Boolean bindings in a query. Paths beyond that depth, unresolved recursion, repeated allocations at one instruction and correlations involving mutable or opaque values can still lose precision. The golden fixtures `transitive_init_valid`, `transitive_init_errors`, `object_effects_valid`, `object_effects_errors`, `member_order_valid`, `member_order_errors`, `member_returns_valid`, `member_returns_errors`, `nested_paths_valid` and `nested_paths_errors` exercise both accepted and rejected paths.

Before a nested call, the compiler copies pending variable arguments into temporaries. In `first(x, change())`, the first argument keeps the value from before `change()` runs.

### Checks and messages

| Check | Example | Message |
|---|---|---|
| Duplicate class (same scope) | `class A {} class A {}` | `class 'A' is already declared in this scope` |
| Duplicate function | `function f() {}` twice | `function 'f' is already declared in this scope` |
| Duplicate method | two `get` in a class | `method 'get' is already declared in this class` |
| Duplicate parameter | `function f(int a, int a)` | `parameter 'a' is already declared in 'f'` |
| Constructor of another name (bonus) | `Counter2(int d) {}` in `Counter` | `constructor 'Counter2' must have the name of its class 'Counter'` |
| Two constructors with the same parameters (bonus) | `Counter(int a)` and `Counter(int b)` | `constructor 'Counter' with parameters (int) is already declared` |
| Undeclared class | `new Missing()` | `undeclared class 'Missing'` |
| Unknown class as a type | `Missing m;` | `unknown type 'Missing'` (Mostafa's rule) |
| Not a class | `new x()` | `'x' is not a class` |
| Class without constructor given arguments | `new Plain(5)` | `class 'Plain' has no constructor, so 'new Plain' takes no arguments` |
| Constructor arguments (one constructor) | `new Solo("x")` | `type mismatch in argument 1 of 'Solo': expected int, got string` |
| No constructor fits (several constructors) | `new Counter("one")` | `no constructor of class 'Counter' matches this call with 1 argument` |
| Equally ranked constructors | `new Pair(1, 2)` with `Pair(float,int)` and `Pair(int,float)` | `ambiguous constructor call for class 'Pair' with 2 arguments` |
| Undeclared function | `missing(1)` | `undeclared function 'missing'` |
| Name is not a function | `int x; x();` | `'x' is not a function` |
| Wrong argument count | `add(1)` | `function 'add' expects 2 arguments, got 1` |
| Wrong argument type | `add(1, "two")` | `type mismatch in argument 2 of 'add': expected int, got string` |
| Undeclared object | `unknown.value = 1;` | `undeclared variable 'unknown'` (only this one message, nothing about `value`) |
| Object not yet given a value | `Counter c; c.get();` | `object 'c' is used before being initialized` |
| Unknown attribute | `c.nope = 1;` | `class 'Counter' has no attribute 'nope'` |
| Unknown method | `c.nope();` | `class 'Counter' has no method 'nope'` |
| Method used as an attribute | `int k = c.get;` | `'get' is a method of class 'Counter'; call it with ()` |
| Attribute called as a method | `c.value();` | `'value' is an attribute of class 'Counter', not a method` |
| Member of a non-object | `int i; i.value = 1;` | `cannot access member 'value' of a value of type int` |
| Method on a non-object | `i.get();` | `cannot call method 'get' on a value of type int` |
| Method arguments | `c.add()` / `c.add("x")` | `method 'Counter.add' expects 1 argument, got 0` / `type mismatch in argument 1 of 'Counter.add': expected int, got string` |
| Wrong type written to an attribute | `c.value = "text";` | `type mismatch in assignment to 'value': expected int, got string` |
| Writing a constant attribute | `c.MAX = 5;` | `cannot assign to constant 'MAX'` |
| `this` outside a class | `int t = this.value;` | `'this' can only be used inside a class` |
| Wrong return type | `function int f() { return "x"; }` | `type mismatch in return of 'f': expected int, got string` |
| Missing return value | `function int f() { return; }` | `function 'f' must return a value of type int` |
| Value returned by a function with no type | `function f() { return 1; }` | `function 'f' returns no value, so 'return' cannot have one` |
| Typed function without any `return` (bonus) | `function int f() { }` | `function 'f' has no return statement but must return int` |
| Typed function with a reachable exit without a value | `function int f(bool b) { if (b) then return 1; }` | `function 'f' can finish without returning int` |
| `return` outside a function | `return 3;` at top level | `'return' is only allowed inside a function` |
| Using the result of a function with no type | `int v = nothing();` | `type mismatch in initializer of 'v': expected int, got void` |

A call, member access or object creation that fails returns an error-typed expression with no operand. An enclosing operator suppresses follow-up type errors. A failed initializer or assignment leaves the destination's initialization flag unchanged. Reading that still-uninitialized destination later produces the usual initialization diagnostic. Returning a void call from a typed function is diagnosed as a return type mismatch, and accessing a field on a void call is an invalid receiver error. The `integration_errors` golden test covers these cases.

### Quadruples

| Quadruple | Meaning |
|---|---|
| `(FUNC, name, -, -)` | start of a function, method or constructor (`Counter.get`, `Counter.new`) |
| `(FORMAL, p, -, -)` | one parameter, in order, right after `FUNC` |
| `(ENDFUNC, name, -, -)` | end of the body |
| `(RETURN, v, -, -)` / `(RETURN, -, -, -)` | `return v;` / `return;`. `v` is converted to the return type first |
| `(PARAM, v, -, -)` | pass one argument. All arguments are evaluated first, then passed left to right |
| `(CALL, f, n, t)` | call `f` with the last `n` `PARAM`s; `t` receives the result. `t` is `-` when there is no result |
| `(NEW, Class, -, t)` | create an object of `Class` in `t` |
| `(GETFIELD, obj, Class.attr, t)` | `t = obj.attr` |
| `(SETFIELD, obj, Class.attr, v)` | `obj.attr = v` |
| `(CLASS, Name, -, -)` / `(ENDCLASS, Name, -, -)` | start and end of a class body. Initializers of attributes (`int step = 1;`) are the plain `(=, 1, -, step)` quadruples between them |

- **Methods take the object first.** A method call is `(PARAM, obj)`, then one `PARAM` per argument, then `(CALL, Class.method, n, t)`, where `n` counts the object too. Inside a class, a plain `reset()` passes `this`.
- **Object creation** is `(NEW, C, -, t)`, then the constructor call with `t` as its first parameter: `(PARAM, t)`, the arguments, `(CALL, C.new, n, -)`. The value of the expression is `t`. A class with no constructor only gets `NEW`.
- **Compound updates of an attribute** load, compute and store: `c.value += 2` is `(GETFIELD, c, Counter.value, t1)`, `(+, t1, 2, t2)`, `(SETFIELD, c, Counter.value, t2)`. `c.value++` is the same with `1`.
- **`int` to `float`** (Mostafa's `INTTOFLOAT`) is applied to arguments, return values and attribute stores when the target is `float`.
- **Inside a method, a plain attribute name** (`value`) is the attribute of the current object and appears in quadruples as just `value` (or `value#ID` when another symbol has the same name, as for two classes sharing an attribute name). `this.value` is explicit and gives `GETFIELD`/`SETFIELD` on `this`.

Example (class above, then `Counter c = new Counter(5); c.value = 7; int g = c.get();`):

```text
(NEW, Counter, -, $t2)          (PARAM, c, -, -)
(PARAM, $t2, -, -)              (CALL, Counter.get, 1, $t3)
(PARAM, 5, -, -)                (=, $t3, -, g)
(CALL, Counter.new, 2, -)       (SETFIELD, c, Counter.value, 7)
(=, $t2, -, c)
```

### Design decisions

- **Forward calls.** The compiler buffers the source and parses it twice. The first pass collects signatures. The second validates calls and emits the final report. Functions and methods may call later definitions, and methods can use constructors declared later in the class. Class names used as types still require a visible class declaration.
- **Overloading:** functions and methods cannot be overloaded. Constructors can differ in their parameter lists. Among compatible constructors, an exact match wins, followed by the signature requiring the fewest `int`-to-`float` conversions. Equal best scores are ambiguous and rejected before object creation. Invalid duplicate declarations are excluded from selection.
- **Scopes:** a class opens a member scope and each function or constructor opens a parameter scope inside it. `end_parameters()` calls Amira's `use_scope_for_body()`, so the body's `{` reuses that scope: `function f(int a) { int a; }` reports a duplicate, while a nested `{ int a; }` inside the body shadows the parameter (the inner one prints as `a#N`). Parameters are gone after `}`.
- **Syntax errors:** when the parser recovers at the top level, `reset_control()` (Amira) closes open blocks and unfinished `if`/loop/`switch` constructs, then `classes_recover()` forgets the discarded function or class (see the `class_recovery` and `methods_recovery` golden tests). The order matters: `reset_control()` first, because it pops each construct and leaves the scopes it opened.
- **Control flow inside methods:** `if`, loops, `switch`, `break` and `continue` work inside methods and functions. Typed functions and methods must return a value on every path that can reach their end. The compiler follows jump targets and treats each return as a terminal instruction. Known Boolean conditions, including literal tests and comparisons of numeric literals, take their known branch. Conditions whose value is unknown are conservatively treated as potentially taking either branch. A loop with no reachable exit is valid. See `methods_control` and `return_paths`.

Nothing in Member 4's part is waiting on another member any more.

Extra checks beyond the project document are marked *(bonus)* in the table above. The constructors themselves are also a bonus feature.
