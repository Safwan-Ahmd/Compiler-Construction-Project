# Citu Compiler – Phase 6 (Lexer + Parser + Semantic Analyzer + Code Generation + Optimizer + Executable Generation + Linker)

Hand-written **lexer**, **recursive-descent parser**, **semantic analyzer**, **code generator** (three-address code / quadruples), **optimizer**, **x86-64 assembly generator** and **assembler/linker driver** (C++17)
for the Citu educational language. It follows the grammar and the intermediate file formats
from the Phase-1 report (`doc/BSCS23083_CC_Project_Phase_1.pdf`).

## Project structure

```
include/  Token.h  Lexer.h  AST.h  Parser.h  Semantic.h  CodeGen.h  Optimizer.h  AsmGen.h  IRInterpreter.h
src/      Token.cpp  Lexer.cpp  AST.cpp  Parser.cpp  Semantic.cpp  CodeGen.cpp  Optimizer.cpp  AsmGen.cpp  IRInterpreter.cpp  main.cpp
examples/ prog1.citu  prog2.citu  prog3.citu      (the 3 Phase-1 programs)
tests/    valid/  invalid/  semantic_invalid/  semantic_warn/  run/  run_error/  opt/  expected/  run_tests.sh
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
./citu examples/prog2.citu --ir --opt1 # Optimizer 1 (local / basic-block)
./citu examples/prog2.citu --ir --opt2 # Optimizer 2 (CSE + strength reduction)
./citu examples/prog2.citu --ir --opt  # same as --opt2
./citu examples/prog2.citu --asm       # x86-64 assembly (Phase 6)
./citu examples/prog2.citu --obj p2.o  # assemble to an object file (Phase 6)
./citu examples/prog2.citu --exe p2    # assemble + link a native executable, then ./p2
./citu examples/prog2.citu -o out/p2   # also writes out/p2.tokens .ast .sym .ir .quad .s
make demo                              # runs the 3 examples, writes out/*.tokens, .ast, .sym
make test                              # automated tests (incl. optimizer tests)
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

## Optimizer 1 & 2 (Phase 5)

`include/Optimizer.h`, `src/Optimizer.cpp`. The optimizer works on the quadruple list produced by
the code generator (plain code generation, with no flag, stays unoptimized). All passes are
repeated until a full round changes nothing, because one optimization often exposes another.

```
./citu prog.citu --ir --opt1      # Optimizer 1
./citu prog.citu --ir --opt2      # Optimizer 2  (= --opt)
./citu prog.citu --run --opt2     # run the optimized code
```

### Optimizer 1 (`--opt1`) - local / basic-block

| Pass | Example |
|------|---------|
| Constant folding (32-bit wrap-around) | `t1 = 2 + 3` -> `t1 = 5` |
| Algebraic simplification | `x+0`, `0+x`, `x*1`, `1*x` -> `x`; `x*0` -> `0`; `x > x` -> `0` |
| Copy / constant propagation (per basic block, also into `ifFalse`) | `a = 4; b = a; t = b + a` -> `t = 8` |
| Merge temporary copy | `t2 = i + 1; i = t2` -> `i = i + 1` |
| Constant branch folding | `ifFalse 1 goto L` removed; `ifFalse 0 goto L` -> `goto L` |
| Unreachable code | instructions between a `goto` and the next label |
| Dead temporaries | `t = ...` that nobody reads |
| Redundant jumps / unused labels | `goto L; L:`, `ifFalse c goto L; L:`, labels nobody jumps to |

### Optimizer 2 (`--opt2`, `--opt`) - Optimizer 1 plus

| Pass | Example |
|------|---------|
| Common subexpression elimination (local to a basic block, `a+b` = `b+a`) | `c = a + b; d = b + a` -> `c = a + b; d = c` |
| Strength reduction | `x * 2`, `2 * x` -> `x + x` |
| Jump threading | `goto L1 ... L1: goto L2` -> `goto L2` |

### Safety rules (why the optimized program prints the same numbers)

* Known facts (copies, constants, available expressions) are forgotten at every label and `goto`
  (control may arrive from elsewhere, e.g. a loop's back edge) and whenever a name is reassigned.
* Only compiler temporaries are ever deleted or renamed. User variables are never removed, and
  a user variable called `t1` is never confused with a temporary (generated temporaries skip
  declared names and the optimizer receives the exact set of temporaries).
* A temporary is merged into `x = t` only if nothing in between reads or writes `x` and no
  jump / label lies in between.

Example (`tests/opt/cse.citu`, loop body only):

```
plain                 --opt1                --opt2
t4 = a + b            t4 = t2 + t3          t4 = t2 + t3
c = t4                c = t4                c = t4
t5 = b + a            t5 = t3 + t2          d = t4
d = t5                d = t5                t8 = t4 * t4
t6 = a + b            t6 = t2 + t3          e = t8
t7 = a + b            t7 = t2 + t3          t9 = t4 + t4
t8 = t6 * t7          t8 = t6 * t7          t10 = t9 + t8
e = t8                e = t8
...
```

### Testing the optimizer

`make test` (section 7) checks, for every program in `tests/opt/`: the exact `--opt1` and `--opt2`
IR (`NAME.opt1.ir`, `NAME.opt2.ir`); and for every program in `tests/run/` and `tests/opt/` that the
program prints **exactly the same** output plain, with `--opt1`, `--opt2` and `--opt`. It also checks
that plain mode does not optimize and that Optimizer 2 really removes more than Optimizer 1.

## Executable generation and linker (Phase 6)

`include/AsmGen.h`, `src/AsmGen.cpp`. The (optionally optimized) quadruples become a native Linux
x86-64 program. Needs `gcc` (it drives the GNU assembler `as` and the linker `ld`).

```
Citu source -> Lexer -> Parser -> Semantic -> CodeGen (quadruples) -> Optimizer (optional)
            -> AsmGenerator (.s) -> assembler (.o) -> linker -> executable
```

```bash
./citu prog.citu --asm [--opt2]          # print the assembly
./citu prog.citu --obj prog.o [--opt2]   # stage 1 only: assemble to an ELF object file
./citu prog.citu --exe prog [--opt2]     # stages 1 + 2: executable (object file is temporary)
./prog                                   # runs natively, prints what likho(...) prints
```

| Citu / quadruple | x86-64 (AT&T) |
|------------------|---------------|
| `x = y` | `movl y, %eax` / `movl %eax, x` |
| `t = a + b`, `t = a * b` | load `a` into `%eax`, `b` into `%ecx`, `addl` / `imull`, store |
| `t = a > b` | `cmpl %ecx, %eax` / `setg %al` / `movzbl %al, %eax` (signed, gives 0 or 1) |
| `ifFalse c goto L` | `cmpl $0, c` / `je .Lcitu_L` |
| `goto L`, `L:` | `jmp .Lcitu_L`, `.Lcitu_L:` |
| `param x` / `call likho, 1` | `x` into `%esi`, format string into `%rdi`, `call printf@PLT` (`"%d\n"`) |

Design points

* Every variable and temporary is a 32-bit zero-initialized static in `.bss` (so unassigned variables read as 0,
  as in the IR interpreter). Its symbol is `citu_v_<name>`, so a Citu variable called `main`, `printf`, `puts`,
  `exit` or `write` cannot clash with a C library symbol. Labels are local (`.Lcitu_L1`).
* Arithmetic is 32-bit two's complement (`addl`, `imull`), identical to the IR interpreter.
* `main` pushes `%rbp` only, so `%rsp` is 16-byte aligned at `call printf` as the System V ABI requires.
  The assembly carries `.note.GNU-stack` (non-executable stack).
* The assembler/linker are started directly (`fork`/`exec`, no shell), so output paths with spaces or quotes
  are safe, and the temporary `.s` / `.o` files live in `/tmp` and are deleted afterwards.
* Assembly output is deterministic (variables are listed in sorted order); each instruction group is
  preceded by its three-address code as a comment.

Testing: `make test` (section 8) builds every program in `tests/run/` and `tests/opt/` as a native
executable (plain, `--opt1`, `--opt2`) and requires exit code 0 and exactly the expected output; it also checks
the assembly properties above, the ELF object file, and that a bad `--exe` path fails cleanly.
Native executables were also compared with the IR interpreter on hundreds of random programs.
