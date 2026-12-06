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
//   generate()  Phase 4: plain, unoptimized three-address code.
// All optimization lives in the separate Optimizer module (Phase 5,
// Optimizer.h / Optimizer.cpp), which works on the quadruple list.
class CodeGenerator {
public:
    const std::vector<Quad>& generate(const ProgramNode& program);

    std::string dumpTAC()   const;
    std::string dumpQuads() const;
    std::string dump()      const { return dumpTAC(); }

    const std::vector<Quad>& instructions() const { return code; }
    // Names of the compiler-generated temporaries (t1, t2, ...). The optimizer
    // needs them to tell a temporary from a user variable that happens to be
    // called "t1".
    const std::unordered_set<std::string>& temporaries() const { return temps; }

private:
    std::vector<Quad> code;
    int tempCount  = 0;
    int labelCount = 0;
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
};

#endif
