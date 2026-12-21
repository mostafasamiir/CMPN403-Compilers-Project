# Phase II workload • Week 14

This plan builds on [Phase I ownership](WORKLOAD.md) and covers the [course brief](CMPN403%20-%20Project%20Document.md). Keep the existing Flex lexer and Bison grammar. Add semantic actions, diagnostics and intermediate code. Each owner delivers code, positive and negative tests, expected output and their own report section.

## Who builds what

| Owner | Phase I foundation | Phase II responsibility | Live demonstration |
| --- | --- | --- | --- |
| Adam Amr (@Adam-Amr1) | Lexer and integration | Token values, diagnostics, shared storage and compiler output | Trace an identifier from a source line to a symbol entry and a printed quadruple. Recover from a bad statement. |
| Mostafa Samir (@mostafasamiir) | Declarations and expressions | Types, variable checks, expression and assignment code | Trace precedence, temporary values and a rejected assignment. |
| Amira El Wakeel (@amiraelwakeel) | Blocks and control flow | Scope transitions, branches, loops and switch | Trace a shadowed name and the targets of nested jumps. |
| Ali Osama (@ali0sama) | Functions, classes and objects | Signatures, member resolution, calls and object operations | Trace object creation, a field update and a method call with a wrong argument. |

## Start together, then work independently

1. In one kickoff session, agree on the contracts below. Each owner writes their own declarations, minimal buildable stubs and one example test. Adam connects the files to the build. Start fixtures and module tests immediately.
2. Merge one baseline that builds and still runs the Phase I syntax suite. Branch from it. Replace only your own stubs. Use small hand-built symbol records, typed operands and captured quadruples in module tests until the other implementations land.
3. Keep the existing owner sections of `src/parser.y`. Put helper logic in separate C modules. Adam edits the shared Bison declarations, error callback and driver. Send him any needed semantic value types and token declarations at kickoff. Agree on interface changes with consumers before merging them.
4. Merge small changes as they pass tests. Each author resolves their conflicts and fixes their failing cases. Pair early on the cross-section tests below. Everyone runs the combined suite before submission.

### Contracts to freeze at kickoff

| Provider | What consumers can rely on |
| --- | --- |
| Adam | Owned identifier/literal values and source lines. Stable symbol IDs, scope IDs and parent links. Enter/leave scope, insert, find in one scope, look up from innermost scope outward, enumerate retained entries. Distinct syntax and semantic diagnostic functions and counts. |
| Adam | Append and print `(op, arg1, arg2, result)` records in order. Generate unique temporaries and labels distinct from user names. Agree on empty operands and how shadowed names appear. Feature owners choose operations and emission order. |
| Mostafa | Common type including class identity, compatibility rules, typed expression result with operand and error state, writable target with optional receiver. Shared argument and assignment type comparison. |
| Amira | Block entry/exit hooks, loop and switch target stack, and a way to reuse a function's parameter scope for its body. |
| Ali | Function and class registration, parameter signatures, class member lookup by receiver type, field targets, object creation and typed call results. |

Agree on forward references, shadowing, what counts as a read, initialization across branches, diagnostic severity and output after errors. Record decisions in the tests. A practical starting policy is to retain the symbol table for inspection, suppress misleading follow-up errors on invalid operands and clearly mark incomplete quadruple output.

## Individual checklists

### Adam • Lexer, shared storage and diagnostics

- [x] Pass token values and line information safely from Flex to Bison. Handle input files, initialization, cleanup and the final display of syntax errors, semantic errors, quadruples and the symbol table.
- [x] Implement the generic scope and symbol operations above. Store name, kind, type, scope, declaration line, initialization and usage flags, plus links to owner, signature or member scope as applicable. Support variables, constants, functions, parameters, classes, attributes, methods and objects. Keep closed scopes printable and exclude them from ordinary lookup.
- [x] Implement the quadruple list, temporary and label generators, and output formatting. Test insertion order, uniqueness and retained symbols independently of parser actions.
- [x] Implement line-numbered syntax diagnostics and recovery at a safe top-level boundary. Coordinate with Amira on nested recovery. Check two independent errors and a valid statement after an error. Avoid repeated reports or infinite recovery at end of file.
- [x] Update `Makefile`, `build.bat` and test runners. Document tools, build instructions and all tokens with descriptions using `docs/tokens.md`. Identify the class-related subset with Ali.

### Mostafa • Declarations, types and expressions

- [x] Own `program`, `top_item`, declarations, `lvalue`, assignments, expressions and `primary`. Wire Adam's top-level recovery into your rules. Register variables, constants and object variables. Use Ali's class lookup for named types.
- [x] Detect same-scope variable conflicts, improper type use, reads before initialization and unused variables. Track reads separately from writes and check retained entries at the end. Cover nested names and object variables.
- [x] Check initializers, arithmetic, comparisons, logical and unary operators, simple and compound assignments and updates. Emit corresponding quadruples in precedence order. Reuse the same compatibility check for field initializers and writes. Ask Ali to emit field loads/stores.
- [x] Test every primitive type, incompatible operands, repeated declarations, initialized but unread variables and mixed expressions. Verify the exact operation order for `x = a + b * c`.
- [x] Write the project overview and declaration/expression operation reference. Assemble the team's completed sections into the single submission document.

### Amira • Scopes, recovery inside blocks and control flow

- [x] Own statements, declaration lists, blocks and control-flow rules. Enter and exit scopes at the correct grammar positions. Test declarations at block start, shadowing, sibling isolation and restoration of the outer binding.
- [x] Emit branches, labels and jumps for if/else, while, repeat-until, for and switch, including cases and default. Route break and continue to the appropriate enclosing construct. Test nested targets and the for-loop update path.
- [x] Use Adam's diagnostics to recover at safe statement or block boundaries. Restore scope and control-flow state on discarded constructs. Test a malformed nested block followed by a valid outer statement.
- [x] Document scope behavior and each control-flow operation. Maintain a combined example exercising declarations, nested control flow and a method call using fixtures supplied by Mostafa and Ali.

### Ali • Functions, classes and objects

- [x] Own function declarations, parameters, return statements, calls, argument lists, classes, members, object creation, member access and method calls. Register signatures and member scopes. Use Amira's body hooks and Mostafa's declaration logic.
- [x] Detect duplicate classes in the same scope, undeclared classes or objects, missing fields or methods, incompatible field assignments and wrong method argument counts or types. Resolve members against the receiver's class, including chained access.
- [x] Emit function/method entry and exit, parameters, calls, returns, object instantiation and field reads/writes. Test two classes sharing a member name, valid calls and one failing case per required class check.
- [x] Document class declarations, attributes, methods, object declaration and instantiation, dot reads/writes and method calls. List class-related tokens with Adam and describe all function, class and object operations.

## Cross-section tests

The integrated tests in `tests/phase2/golden/` cover the boundaries below. See [the report](docs/report.md#9-testing) for the test names and demonstration inputs.

| Pair | Boundary and expected result |
| --- | --- |
| Adam + Mostafa | A variable written but never read remains visible in the printed table and receives the agreed unused diagnostic. |
| Adam + Amira | After a syntax error in a nested block, lookup finds the outer symbol and the next error has the correct line. |
| Adam + Ali | Two method signatures remain linked to the right classes after their scopes close. |
| Mostafa + Amira | An inner declaration hides the outer one only inside the block. Check initialization on a conditional path against the agreed policy. |
| Mostafa + Ali | Class fields reuse `var_decl` in class context. For `obj.x = value`, Ali resolves the field, Mostafa checks compatibility, then Ali emits the store. A missing receiver produces one diagnostic. |
| Amira + Ali | A method body can read its parameters. A nested block can shadow a name. No parameter leaks after the return. |

## Submission checks

- [x] **Source** — Each owner submits source and tests. Build on both supported platforms. Run all Phase I valid/invalid syntax fixtures, separating syntax acceptance from new semantic failures. Verify expected Phase II diagnostics, table entries and quadruple operands and order.
- [x] **File-based demonstration** — Run a valid program and separate syntax-error and semantic-error files. Check all four required outputs. Include object creation, attribute modification, a method call and class-related failures.
- [x] **One report assembled** — Mostafa collects the overview, tools, every token and description, every emitted quadruple with operands and a short description, supported class/object syntax and explicit class token and operation lists. Sections are assembled in [the report](docs/report.md) and checked against the integrated tests.
- [ ] **Final team review and sign-off** — Each member explains their Phase I rule or token, its Phase II action, one successful trace and one failure. Reassign a remaining test or report task if one owner is still blocked on integration.

### Bonus work only after required checks pass

Preserve existing Phase I syntax. The brief treats constructors (Ali), automatic type-conversion quadruples (Mostafa), a GUI (volunteer) and additional semantic checks as bonuses. Examples include invalid break/continue or duplicate switch cases (Amira), constant reassignment (Mostafa), and extra function or constructor checks (Ali). Required method argument checks and class diagnostics stay in the core submission.
