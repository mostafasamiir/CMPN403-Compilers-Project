# Phase II Workload Division

**Goal:** extend the Phase I lexer/parser with a symbol table, quadruple generation, useful syntax-error handling, and semantic checks. The program must report quadruples, syntax/semantic errors, and the symbol table for an input source file.

This split follows the Phase I ownership areas. Members 2, 3, and 4 own semantic checks and quadruples for their language areas. Member 1 owns the shared interfaces, parser-wide behavior, and integration. Work can proceed in parallel after the shared interfaces and small compile-ready scaffolding are agreed and merged.

## Step 0: Everyone Together

Agree on these interfaces before adding semantic actions:

- Symbol kinds and fields for variables, constants, functions, classes, attributes, methods, objects, and scopes.
- Scope creation, exit, and lookup rules, including shadowing and duplicate declaration behavior.
- Declaration-order/forward-reference policy for classes and functions, so registration and lookup work the same in every section.
- A common type representation and the rules for compatible assignments and operators.
- A quadruple format (suggested: `op, arg1, arg2, result`), temporary names, labels, and the meaning of call/object operations.
- A shared `reportSemanticError(line, message)`-style interface so each feature section reports errors consistently.
- Whether semantic errors allow later checks and quadruple generation to continue, and how syntax errors affect output.
- The output format for diagnostics, quadruples, and the symbol table.

Member 1 publishes the agreed types and function declarations in shared headers, with minimal compile-ready stubs, before feature implementation begins. Freeze these interfaces for the first parallel work round. Members may then implement in separate parser sections/modules and their own tests at the same time. Any needed interface change goes through a small shared PR reviewed by affected owners.

---

## Member 1: Shared Infrastructure & Integration

**Claimed by:** Adam Amr (@Adam-Amr1)

**Owns:** shared symbol-table and quadruple APIs, parser-wide error reporting, build/test integration.

### Tasks

- [ ] Publish the agreed shared headers and compile-ready stubs first, so other members can work against a stable contract.
- [ ] Implement the generic symbol-table storage/API: symbol kinds, types, scope nesting, insert/lookup, shared status fields, and table output. Members 2–4 register their own symbol kinds and perform their checks through it.
- [ ] Implement the generic quadruple list, temporary/label creation, common emit helpers, and final output. Members 2–4 emit operations from their parser sections.
- [ ] Improve syntax diagnostics with line numbers and recovery where safe; track syntax errors so malformed input is reported clearly.
- [ ] Connect parser startup/shutdown and output so one input file reports syntax errors, semantic errors, quadruples, and the symbol table in the agreed format.
- [ ] Update `Makefile`, `build.bat`, and test runners for Phase II modules and output checks; integrate feature branches and resolve shared/build issues.
- [ ] Keep the final project document complete by collecting each owner's section, including the quadruple reference and class/object operations.

### Tests

- [ ] End-to-end programs that show the symbol table and quadruples.
- [ ] Syntax errors that check line-numbered diagnostics and recovery behavior.
- [ ] Regression run of every Phase I valid and invalid input and Phase II output/error tests after each integration.

---

## Member 2: Declarations, Types & Expressions

**Claimed by:** Mostafa Samir (@mostafasamiir)

**Section in** `src/parser.y`: *Program / Declarations / Expressions / Precedence*.

### Tasks

- [ ] Insert variables and constants, including class-typed object variables, through the shared symbol-table API; preserve type, scope, and initialization state.
- [ ] Check duplicate declarations in a scope, assignment/initializer type compatibility, assignment to constants, and use before initialization.
- [ ] Report uses of undeclared variables and constants.
- [ ] Update shared symbol status when a variable is read, written, or initialized; report unused variables according to the team's agreed rule.
- [ ] Check operand and result types for arithmetic, comparison, equality, and logical expressions.
- [ ] Emit quadruples for declarations with initialization, assignments, arithmetic, comparisons, logical operations, and unary operations.
- [ ] Document the operations emitted by this section and the semantic rules it checks.

### Tests

- [ ] Valid declarations and expressions produce the expected symbol entries and quadruples.
- [ ] Invalid cases cover duplicate names, undeclared variables, incompatible types, constant assignment, use before initialization, and unused-variable reporting.
- [ ] Type tests cover each supported primitive type and invalid operator/type combinations.

---

## Member 3: Scopes, Control Flow & Blocks

**Claimed by:** Amira El Wakeel (@amiraelwakeel)

**Section in** `src/parser.y`: *Statements / Blocks / Control Flow*.

### Tasks

- [ ] Use the shared scope API when entering and leaving blocks, and verify nested declarations resolve in the right scope.
- [ ] Check that `if`, `while`, `repeat`, and `for` conditions have the agreed boolean type.
- [ ] Check `break` is inside a loop or switch, and `continue` is inside a loop.
- [ ] Check switches for duplicate case values and more than one `default`.
- [ ] Emit labels and jump quadruples for if/else, loops, and switch; route `break` and `continue` to the correct labels.
- [ ] Document control-flow quadruples and scope behavior.

### Tests

- [ ] Valid nested scopes demonstrate lookup and shadowing behavior.
- [ ] Invalid cases cover out-of-context `break`/`continue`, non-boolean conditions, duplicate cases, and duplicate defaults.
- [ ] Expected control-flow quadruples are checked for if/else, every loop, and switch.

---

## Member 4: Functions, Classes & Objects

**Claimed by:** Ali Osama (@ali0sama)

**Section in** `src/parser.y`: *Functions / Classes & Objects*.

### Tasks

- [ ] Register functions, parameters, classes, attributes, methods, and constructors in the shared symbol table with their types and scopes. Object variables are registered by Member 2; validate their class type and construction here.
- [ ] Check duplicate classes and class members, undeclared classes/objects, and access to undeclared attributes or methods.
- [ ] Check function/method/constructor argument counts and types, return-value compatibility, and class-attribute initializer/assignment compatibility.
- [ ] Check calls to undeclared functions as well as undeclared classes/objects and members.
- [ ] Emit quadruples for parameters, calls, returns, object creation, and attribute reads/writes.
- [ ] Document class/object semantic checks, tokens, and generated operations in the final project document.

### Tests

- [ ] Valid functions, classes, objects, calls, constructors, and member access produce the expected symbol entries and quadruples.
- [ ] Invalid cases cover duplicate/unknown classes, unknown objects or members, wrong argument count/type, incompatible attribute assignment, and return-type mismatch.

---

## Integration milestones

| Milestone | Done when |
|---|---|
| Shared contract frozen | The symbol-table, type, quadruple, diagnostics, and output interfaces are written down; Member 1 has merged compile-ready headers/stubs. |
| Parallel feature work | Members 2–4 implement in their owned parser sections/modules and write their tests against the frozen contract. Member 1 completes the generic infrastructure alongside them. |
| Sections complete | Each member's semantic checks and quadruples pass their focused tests. |
| Integrated | All Phase I and Phase II tests pass; diagnostics and output match the agreed format. |
| Submission ready | Source and project document include the required quadruple and class/object references. |

## Working rules

- Keep each member's changes in their owned parser section. Coordinate shared declarations or parser-wide changes with Member 1 and the affected section owner.
- Agree on an interface before changing shared data structures or output formats.
- Add a focused test for every semantic rule and quadruple behavior.
- The GUI and automatic type-conversion quadruples are optional bonus work; complete the required checks and outputs first.
