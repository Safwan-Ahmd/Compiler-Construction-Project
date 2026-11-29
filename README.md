# Citu Compiler – Phase 4 Part 1 (Lexer + Parser + Semantic Analyzer + Code Generation)

Hand-written **lexer**, **recursive-descent parser**, **semantic analyzer** and **code generator** (three-address code / quadruples, C++17)
for the Citu educational language. It follows the grammar and the intermediate file formats
from the Phase-1 report (`doc/Citu_Phase1_Report.pdf`).

## Project structure

```
include/  Token.h  Lexer.h  AST.h  Parser.h  Semantic.h  CodeGen.h  IRInterpreter.h
src/      Token.cpp  Lexer.cpp  AST.cpp  Parser.cpp  Semantic.cpp  CodeGen.cpp  IRInterpreter.cpp  main.cpp
examples/ prog1.citu  prog2.citu  prog3.citu      (the 3 Phase-1 programs)
tests/    valid/  invalid/  semantic_invalid/  semantic_warn/  run/  run_error/  expected/  run_tests.sh
doc/      Citu_Phase1_Report.pdf / .tex            (Phase-1 report)
Makefile  README.md
```

## Build and run

```bash
make                                   # builds ./citu   (needs g++ with C++17)
./citu examples/prog2.citu             # tokens + AST + result
./citu examples/prog2.citu --tokens    # only tokens
./citu examples/prog2.citu --ast       # only AST
./citu examples/prog2.citu --sym       # only symbol table
./citu examples/prog2.citu --ir        # only three-address code
./citu examples/prog2.citu --quad      # only quadruples
./citu examples/prog2.citu --run       # execute the generated code, print program output
./citu examples/prog2.citu -o out/p2   # also writes out/p2.tokens .ast .sym .ir .quad
make demo                              # runs the 3 examples, writes out/*.tokens, .ast, .sym
make test                              # 50 automated tests
```

Exit code: `0` = program accepted (warnings allowed), `1` = lexical / syntax / semantic
error (messages go to stderr with line numbers).

## Lexer

Keywords `int32 medalo agar magar jabtak shuro khatam likho`; identifiers
`letter (letter|digit|_)*` (keywords take priority); numbers `-? digit+`
(must fit in 32 bits); operators `+ * >`; delimiters `( ) ;`; whitespace skipped;
`EOF` token at the end. Illegal characters, identifiers starting with `_`,
a `-` that is not the sign of a number, and out-of-range integers are lexical errors.

`.tokens` format (one token per line): `<CATEGORY> <lexeme> <line>`, e.g.
`KEYWORD int32 1`, ending with `EOF $ <line>`.

## Parser

Grammar (Phase-1, Section 2.2):

```
Program        ::= StatementList EOF
StatementList  ::= Statement StatementList | ε
Statement      ::= Declaration | Assignment | IfStatement | WhileStatement | PrintStatement | Block
Declaration    ::= int32 Identifier ;
Assignment     ::= Identifier medalo Expression OptSemi
PrintStatement ::= likho ( Expression ) OptSemi
OptSemi        ::= ; | ε
Block          ::= shuro StatementList khatam
IfStatement    ::= agar ( Condition ) Block ElsePart
ElsePart       ::= magar StatementList | ε
WhileStatement ::= jabtak ( Condition ) Block
Condition      ::= Expression > Expression
Expression     ::= Term { + Term }        Term ::= Factor { * Factor }
Factor         ::= Identifier | Number | ( Expression )
```

* `*` binds tighter than `+`; both are left-associative.
* The `magar` (else) part is a StatementList and runs to the next unmatched
  `khatam` or the end of the program. Put code that must run afterwards *before*
  the `agar`, or wrap the if-else in `shuro … khatam`.
* Syntax errors use panic-mode recovery, so several errors can be reported at once.

`.ast` format: indented tree (`Program`, `Declaration name=x`, `Assignment target=x`,
`BinaryOp op=+`, `Number 25`, …). Example (`examples/prog1.citu`):

```
Program
  Declaration name=x
  Assignment target=x
    Number 25
  Print
    Identifier x
```

## Semantic analyzer (Phase 3)

Runs on the AST after a successful parse (`include/Semantic.h`, `src/Semantic.cpp`).
It builds the **symbol table** (Phase-1 Section 3.3: name, type, scope level, line
declared) and checks:

| Id | Kind    | Rule |
|----|---------|------|
| E1 | error   | A variable may be declared only once (single global scope, scope level 0; blocks do not open a new scope). |
| E2 | error   | Every variable that is read or assigned must have been declared **earlier** in the program (use before declaration is an error). |
| E3 | error   | Type rules: operands of `+`, `*`, `>` and the right-hand side of `medalo` / `likho` must be `int32`; `agar` / `jabtak` conditions must be comparisons. (`>` yields `bool`.) |
| W1 | warning | A variable read before it is *definitely assigned*. Flow-sensitive: an assignment counts after an `agar/magar` only if made in **both** branches, and assignments inside a `jabtak` body do not count after the loop. |
| W2 | warning | A variable is declared but never read. |

Errors make the compiler exit with code 1; warnings do not. Diagnostics are sorted
by line, e.g. `Semantic error at line 2: Variable 'y' is not declared`.

`.sym` format (Phase-1 Section 4.3):

```
Name          Type     Scope   Line
------------------------------------
a             int32    0       1
b             int32    0       2
result        int32    0       3
```

## Code generation (Phase 4, part 1)

`include/CodeGen.h`, `src/CodeGen.cpp`. The AST of a semantically valid program is
translated into a list of quadruples `(op, arg1, arg2, result)`, which print either as
**three-address code** (`.ir`) or as **quadruples** (`.quad`) - both formats are exactly
those of Phase-1 Section 4.4. Declarations generate no code.

| Citu | Three-address code |
|------|--------------------|
| `x medalo a + 5 * b` | `t1 = 5 * b` / `t2 = a + t1` / `x = t2` |
| `likho(e)` | `param e` / `call likho, 1` |
| `agar (c) shuro A khatam` | `ifFalse c goto L1` / A / `L1:` |
| `agar (c) shuro A khatam magar B` | `ifFalse c goto L1` / A / `goto L2` / `L1:` / B / `L2:` |
| `jabtak (c) shuro B khatam` | `L1:` / cond / `ifFalse c goto L2` / B / `goto L1` / `L2:` |

Temporaries are `t1, t2, ...`, labels `L1, L2, ...`. `>` produces `0` or `1`.

Example (`examples/prog2.citu`):

```
t1 = 5 * b          (*, 5, b, t1)
t2 = a + t1         (+, a, t1, t2)
result = t2         (=, t2, _, result)
param result        (param, result, _, _)
call likho, 1       (call, likho, 1, _)
```

**Verification.** `./citu prog.citu --run` executes the quadruples (32-bit wrap-around
arithmetic, unassigned variables read as 0, loops stopped after 5 million steps) and
prints the values passed to `likho`. `make test` compares these outputs with expected
results written by hand (`tests/run/*.out`).

## Submission

1. Push the whole project (including `doc/`) to your GitHub repository.
2. Make sure `umarsuleman@gmail.com` and `mscs24052@itu.edu.pk` have access.
3. On Google Classroom submit only:

```
Student ID: <your-id>
Repository URL: https://github.com/<user>/<repo>
Commit Hash: <hash from `git rev-parse HEAD`>
```
