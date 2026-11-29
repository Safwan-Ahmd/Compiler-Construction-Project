#ifndef CODEGEN_H
#define CODEGEN_H

#include "AST.h"
#include <string>
#include <vector>

// One quadruple (op, arg1, arg2, result). The same object prints as
//   * three-address code  ("t1 = 5 * b")           -> .ir file
//   * quadruple           ("(*, 5, b, t1)")         -> .quad file
// exactly as in Phase-1 Section 4.4.
//
//   op        arg1    arg2    result   TAC text
//   + * >     x       y       t       t = x op y
//   =         x       -       v       v = x
//   param     x       -       -       param x
//   call      likho   1       -       call likho, 1
//   label     L       -       -       L:
//   ifFalse   t       L       -       ifFalse t goto L
//   goto      L       -       -       goto L
struct Quad {
    std::string op, arg1, arg2, result;
    std::string toTAC() const;
    std::string toQuad() const;
};

class CodeGenerator {
public:
    // Generate code for a whole (semantically valid) program.
    const std::vector<Quad>& generate(const ProgramNode& program);

    std::string dumpTAC()   const;   // .ir   file text
    std::string dumpQuads() const;   // .quad file text
    std::string dump()      const { return dumpTAC(); }

    const std::vector<Quad>& instructions() const { return code; }

private:
    std::vector<Quad> code;
    int tempCount  = 0;
    int labelCount = 0;

    std::string newTemp();
    std::string newLabel();
    void emit(const std::string& op, const std::string& a1 = "",
              const std::string& a2 = "", const std::string& res = "");

    // Returns the place (literal, variable or temporary) holding the value.
    std::string genExpr(const ASTNode* node);
    void genStatement(const ASTNode* node);
    void genList(const std::vector<ASTPtr>& stmts);
};

#endif
