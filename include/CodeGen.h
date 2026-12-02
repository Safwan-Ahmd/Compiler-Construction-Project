#ifndef CODEGEN_H
#define CODEGEN_H

#include "AST.h"
#include <string>
#include <unordered_set>
#include <vector>

// One quadruple (op, arg1, arg2, result).
// ops: + * >  =  param  call  label  ifFalse  goto
struct Quad {
    std::string op, arg1, arg2, result;
    std::string toTAC() const;    // three-address-code text (.ir)
    std::string toQuad() const;   // quadruple text (.quad)
};

// Code generator.
//   generate()          Phase 4 Part 1: plain, unoptimized three-address code.
//   generateOptimized() Phase 4 Part 2: the same code + "slight" optimizations
//                       (see optimize() in CodeGen.cpp for the list).
// Every optimization keeps the program's behaviour (the values printed by
// likho) exactly the same; this is checked by `make test`.
class CodeGenerator {
public:
    const std::vector<Quad>& generate(const ProgramNode& program);
    const std::vector<Quad>& generateOptimized(const ProgramNode& program);

    std::string dumpTAC()   const;
    std::string dumpQuads() const;
    std::string dump()      const { return dumpTAC(); }

    const std::vector<Quad>& instructions() const { return code; }
    int optimizationsApplied() const { return optCount; }

private:
    std::vector<Quad> code;
    int tempCount  = 0;
    int labelCount = 0;
    int optCount   = 0;
    std::unordered_set<std::string> userNames;   // declared Citu variables
    std::unordered_set<std::string> temps;       // compiler temporaries

    // ---- Part 1: translation ----
    std::string newTemp();
    std::string newLabel();
    void emit(const std::string& op, const std::string& a1 = "",
              const std::string& a2 = "", const std::string& res = "");
    void collectNames(const ASTNode* node);
    std::string genExpr(const ASTNode* node);
    void genStatement(const ASTNode* node);
    void genList(const std::vector<ASTPtr>& stmts);

    // ---- Part 2: optimization (each pass returns true if it changed code) ----
    void optimize();
    static bool isLiteral(const std::string& s);
    bool isTemp(const std::string& s) const { return temps.count(s) > 0; }
    static long long toLong(const std::string& s);
    bool constantFoldPass();        // 2 + 3        -> 5
    bool algebraicPass();           // x+0, x*1, x*0 -> simple copy / constant
    bool propagationPass();         // copy & constant propagation per basic block
    bool mergeTempCopyPass();       // t = a + 1 ; x = t   ->  x = a + 1
    bool constantBranchPass();      // ifFalse <const> -> removed / goto
    bool unreachableCodePass();     // code between goto and next label
    bool deadTempPass();            // temporaries that are never read
    bool redundantGotoPass();       // goto L ; L:
    bool unusedLabelPass();         // labels nobody jumps to
};

#endif
