#include "CodeGen.h"
#include <cctype>

// ======================================================================
//  Quad printing
// ======================================================================
std::string Quad::toTAC() const {
    if (op == "+" || op == "*" || op == ">") return result + " = " + arg1 + " " + op + " " + arg2;
    if (op == "=")       return result + " = " + arg1;
    if (op == "param")   return "param " + arg1;
    if (op == "call")    return "call " + arg1 + ", " + arg2;
    if (op == "label")   return arg1 + ":";
    if (op == "ifFalse") return "ifFalse " + arg1 + " goto " + arg2;
    if (op == "goto")    return "goto " + arg1;
    return "?";
}

std::string Quad::toQuad() const {
    auto f = [](const std::string& s) { return s.empty() ? std::string("_") : s; };
    return "(" + op + ", " + f(arg1) + ", " + f(arg2) + ", " + f(result) + ")";
}

// ======================================================================
//  Part 1 : plain three-address code
// ======================================================================
std::string CodeGenerator::newTemp() {
    // never reuse the name of a user variable (a Citu variable may be called t1)
    std::string name;
    do { name = "t" + std::to_string(++tempCount); } while (userNames.count(name));
    temps.insert(name);
    return name;
}
std::string CodeGenerator::newLabel() { return "L" + std::to_string(++labelCount); }

void CodeGenerator::emit(const std::string& op, const std::string& a1,
                         const std::string& a2, const std::string& res) {
    code.push_back({op, a1, a2, res});
}

void CodeGenerator::collectNames(const ASTNode* node) {
    if (!node) return;
    if (auto d = dynamic_cast<const DeclNode*>(node))        { userNames.insert(d->name); return; }
    if (auto p = dynamic_cast<const ProgramNode*>(node))     { for (auto& s : p->statements) collectNames(s.get()); return; }
    if (auto b = dynamic_cast<const BlockNode*>(node))       { for (auto& s : b->statements) collectNames(s.get()); return; }
    if (auto i = dynamic_cast<const IfNode*>(node))          { collectNames(i->thenBlock.get()); collectNames(i->elsePart.get()); return; }
    if (auto w = dynamic_cast<const WhileNode*>(node))       { collectNames(w->body.get()); return; }
}

const std::vector<Quad>& CodeGenerator::generate(const ProgramNode& program) {
    code.clear();
    temps.clear();
    userNames.clear();
    tempCount = labelCount = 0;
    collectNames(&program);
    genList(program.statements);
    return code;
}

std::string CodeGenerator::genExpr(const ASTNode* node) {
    if (!node) return "0";
    if (auto n = dynamic_cast<const NumberNode*>(node))
        return std::to_string(n->value);
    if (auto id = dynamic_cast<const IdentifierNode*>(node))
        return id->name;
    if (auto bin = dynamic_cast<const BinaryOpNode*>(node)) {
        std::string l = genExpr(bin->left.get());
        std::string r = genExpr(bin->right.get());
        std::string t = newTemp();
        emit(bin->op, l, r, t);
        return t;
    }
    return "0";
}

void CodeGenerator::genStatement(const ASTNode* node) {
    if (!node) return;
    if (dynamic_cast<const DeclNode*>(node)) return;          // declarations: no code

    if (auto a = dynamic_cast<const AssignNode*>(node)) {
        std::string rhs = genExpr(a->expr.get());
        emit("=", rhs, "", a->target);
        return;
    }
    if (auto p = dynamic_cast<const PrintNode*>(node)) {
        std::string v = genExpr(p->expr.get());
        emit("param", v);
        emit("call", "likho", "1");
        return;
    }
    if (auto b = dynamic_cast<const BlockNode*>(node)) { genList(b->statements); return; }

    if (auto i = dynamic_cast<const IfNode*>(node)) {
        std::string c = genExpr(i->condition.get());
        if (i->elsePart) {
            std::string lElse = newLabel(), lEnd = newLabel();
            emit("ifFalse", c, lElse);
            genStatement(i->thenBlock.get());
            emit("goto", lEnd);
            emit("label", lElse);
            genStatement(i->elsePart.get());
            emit("label", lEnd);
        } else {
            std::string lEnd = newLabel();
            emit("ifFalse", c, lEnd);
            genStatement(i->thenBlock.get());
            emit("label", lEnd);
        }
        return;
    }
    if (auto w = dynamic_cast<const WhileNode*>(node)) {
        std::string lBegin = newLabel(), lEnd = newLabel();
        emit("label", lBegin);
        std::string c = genExpr(w->condition.get());
        emit("ifFalse", c, lEnd);
        genStatement(w->body.get());
        emit("goto", lBegin);
        emit("label", lEnd);
        return;
    }
}

void CodeGenerator::genList(const std::vector<ASTPtr>& stmts) {
    for (const auto& s : stmts) genStatement(s.get());
}

std::string CodeGenerator::dumpTAC() const {
    std::string out;
    for (const auto& q : code) out += q.toTAC() + "\n";
    return out;
}
std::string CodeGenerator::dumpQuads() const {
    std::string out;
    for (const auto& q : code) out += q.toQuad() + "\n";
    return out;
}
