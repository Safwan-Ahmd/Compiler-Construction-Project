#ifndef OPTIMIZER_H
#define OPTIMIZER_H

#include "CodeGen.h"
#include <string>
#include <unordered_set>
#include <vector>

// Phase 5 - Optimizer 1 & 2.  Works on the quadruple list made by CodeGenerator.
//
// Optimizer 1  (--opt1)  local / basic-block optimizations
//   - constant folding                (2 + 3 -> 5, 32-bit wrap-around)
//   - algebraic simplification        (x+0, 0+x, x*1, 1*x -> x ; x*0 -> 0 ; x>x -> 0)
//   - copy & constant propagation     (inside a basic block, also into ifFalse)
//   - merge temporary copy            (t = a+b ; x = t  ->  x = a+b)
//   - constant branch folding         (ifFalse 1 .. removed, ifFalse 0 .. -> goto)
//   - unreachable code elimination    (between a goto and the next label)
//   - dead temporary elimination
//   - redundant goto / ifFalse and unused label removal
//
// Optimizer 2  (--opt2, --opt)  everything of Optimizer 1, plus
//   - common subexpression elimination, local to a basic block
//     (a+b and b+a count as the same expression)
//   - strength reduction              (x*2 -> x+x)
//   - jump threading                  (goto L1 ; ... L1: goto L2  ->  goto L2)
//
// All passes are repeated until nothing changes, because one optimization
// often exposes another. Every pass preserves the program's behaviour (the
// values printed by likho); `make test` checks this, including a comparison
// of the unoptimized and optimized program output.
enum class OptLevel {
    None = 0,   // plain three-address code
    Opt1 = 1,   // Optimizer 1
    Opt2 = 2    // Optimizer 2 (includes Optimizer 1)
};

class Optimizer {
public:
    // `temps` = names of the compiler temporaries (CodeGenerator::temporaries()).
    // Only these may be deleted or renamed; user variables never are.
    // Optimizes `code` in place and returns the number of improvements made.
    int run(std::vector<Quad>& code, OptLevel level,
            const std::unordered_set<std::string>& temps);

private:
    int count = 0;
    std::unordered_set<std::string> temps;

    bool isTemp(const std::string& s) const { return temps.count(s) > 0; }
    static bool isLiteral(const std::string& s);
    static long long toLong(const std::string& s);

    // ---- Optimizer 1 ----
    bool constantFold(std::vector<Quad>& code);
    bool algebraic(std::vector<Quad>& code);
    bool propagation(std::vector<Quad>& code);
    bool mergeTempCopy(std::vector<Quad>& code);
    bool constantBranch(std::vector<Quad>& code);
    bool unreachable(std::vector<Quad>& code);
    bool deadTemps(std::vector<Quad>& code);
    bool redundantJump(std::vector<Quad>& code);
    bool unusedLabels(std::vector<Quad>& code);

    // ---- Optimizer 2 ----
    bool commonSubexpr(std::vector<Quad>& code);
    bool strengthReduce(std::vector<Quad>& code);
    bool jumpThread(std::vector<Quad>& code);
};

#endif
