#include "CodeGen.h"
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <unordered_map>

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
    tempCount = labelCount = optCount = 0;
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

// ======================================================================
//  Part 2 : slight optimization of the three-address code
// ======================================================================
const std::vector<Quad>& CodeGenerator::generateOptimized(const ProgramNode& program) {
    generate(program);     // Part 1 code first ...
    optimize();            // ... then optimize it
    return code;
}

bool CodeGenerator::isLiteral(const std::string& s) {
    if (s.empty()) return false;
    size_t i = (s[0] == '-') ? 1 : 0;
    if (i >= s.size()) return false;
    for (; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}
long long CodeGenerator::toLong(const std::string& s) { return std::strtoll(s.c_str(), nullptr, 10); }

static bool isArith(const Quad& q) { return q.op == "+" || q.op == "*" || q.op == ">"; }

// The passes are repeated until nothing changes, because one optimization
// often enables another (e.g. propagation exposes a new constant to fold).
void CodeGenerator::optimize() {
    bool changed = true;
    int rounds = 0;
    while (changed && rounds++ < 100) {
        changed = false;
        changed |= constantFoldPass();
        changed |= algebraicPass();
        changed |= propagationPass();
        changed |= constantBranchPass();
        changed |= unreachableCodePass();
        changed |= mergeTempCopyPass();
        changed |= deadTempPass();
        changed |= redundantGotoPass();
        changed |= unusedLabelPass();
    }
}

// 1. Constant folding: both operands are numbers -> compute at compile time
//    (32-bit wrap-around, same as the runtime).
bool CodeGenerator::constantFoldPass() {
    bool ch = false;
    for (auto& q : code) {
        if (isArith(q) && isLiteral(q.arg1) && isLiteral(q.arg2)) {
            uint32_t a = static_cast<uint32_t>(toLong(q.arg1));
            uint32_t b = static_cast<uint32_t>(toLong(q.arg2));
            int32_t r;
            if (q.op == "+")      r = static_cast<int32_t>(a + b);
            else if (q.op == "*") r = static_cast<int32_t>(a * b);
            else                  r = (static_cast<int32_t>(a) > static_cast<int32_t>(b)) ? 1 : 0;
            q.op = "=";
            q.arg1 = std::to_string(r);
            q.arg2.clear();
            ++optCount; ch = true;
        }
    }
    return ch;
}

// 2. Algebraic simplification: x+0 = 0+x = x ; x*1 = 1*x = x ; x*0 = 0*x = 0
bool CodeGenerator::algebraicPass() {
    bool ch = false;
    for (auto& q : code) {
        if (q.op == "+") {
            if (q.arg2 == "0")      { q.op = "="; q.arg2.clear(); ch = true; ++optCount; }
            else if (q.arg1 == "0") { q.op = "="; q.arg1 = q.arg2; q.arg2.clear(); ch = true; ++optCount; }
        } else if (q.op == "*") {
            if (q.arg1 == "0" || q.arg2 == "0") { q.op = "="; q.arg1 = "0"; q.arg2.clear(); ch = true; ++optCount; }
            else if (q.arg2 == "1") { q.op = "="; q.arg2.clear(); ch = true; ++optCount; }
            else if (q.arg1 == "1") { q.op = "="; q.arg1 = q.arg2; q.arg2.clear(); ch = true; ++optCount; }
        }
    }
    return ch;
}

// 3. Copy / constant propagation inside a basic block.
//    Known facts (name -> number or other name) are forgotten at every label
//    (a jump may arrive there) and when either side is reassigned.
bool CodeGenerator::propagationPass() {
    bool ch = false;
    std::unordered_map<std::string, std::string> known;

    auto kill = [&](const std::string& v) {
        known.erase(v);
        for (auto it = known.begin(); it != known.end();)
            it = (it->second == v) ? known.erase(it) : std::next(it);
    };
    auto subst = [&](std::string& s) {
        if (s.empty() || isLiteral(s)) return;
        auto it = known.find(s);
        if (it != known.end() && it->second != s) { s = it->second; ch = true; ++optCount; }
    };

    for (auto& q : code) {
        if (q.op == "label" || q.op == "goto") { known.clear(); continue; }
        if (isArith(q)) { subst(q.arg1); subst(q.arg2); }
        else if (q.op == "=" || q.op == "param" || q.op == "ifFalse") subst(q.arg1);

        if (!q.result.empty()) {
            kill(q.result);
            if (q.op == "=" && q.arg1 != q.result) known[q.result] = q.arg1;
        }
    }
    return ch;
}

// 4. Merge   t = a op b ; x = t   into   x = a op b   when t is read only there.
bool CodeGenerator::mergeTempCopyPass() {
    std::unordered_map<std::string, int> uses;
    for (const auto& q : code) {
        if (isArith(q)) { ++uses[q.arg1]; ++uses[q.arg2]; }
        else if (q.op == "=" || q.op == "param" || q.op == "ifFalse") ++uses[q.arg1];
    }
    bool ch = false;
    std::vector<Quad> out;
    for (size_t i = 0; i < code.size(); ++i) {
        if (i + 1 < code.size() && isArith(code[i]) && isTemp(code[i].result) &&
            code[i + 1].op == "=" && code[i + 1].arg1 == code[i].result &&
            uses[code[i].result] == 1) {
            Quad merged = code[i];
            merged.result = code[i + 1].result;
            out.push_back(merged);
            ++i; ++optCount; ch = true;
            continue;
        }
        out.push_back(code[i]);
    }
    code.swap(out);
    return ch;
}

// 5. Constant condition: ifFalse 1 goto L -> removed ; ifFalse 0 goto L -> goto L
bool CodeGenerator::constantBranchPass() {
    bool ch = false;
    std::vector<Quad> out;
    for (auto& q : code) {
        if (q.op == "ifFalse" && isLiteral(q.arg1)) {
            ch = true; ++optCount;
            if (toLong(q.arg1) == 0) out.push_back({"goto", q.arg2, "", ""});
            continue;
        }
        out.push_back(q);
    }
    code.swap(out);
    return ch;
}

// 6. Unreachable code: instructions right after an unconditional goto, up to
//    the next label, can never run.
bool CodeGenerator::unreachableCodePass() {
    bool ch = false;
    std::vector<Quad> out;
    bool dead = false;
    for (auto& q : code) {
        if (q.op == "label") dead = false;
        if (dead) { ch = true; ++optCount; continue; }
        out.push_back(q);
        if (q.op == "goto") dead = true;
    }
    code.swap(out);
    return ch;
}

// 7. Dead temporaries: a compiler temporary that is never read is dropped.
//    (User variables are never removed: they are the program's visible state.)
bool CodeGenerator::deadTempPass() {
    std::unordered_map<std::string, int> uses;
    for (const auto& q : code) {
        if (isArith(q)) { ++uses[q.arg1]; ++uses[q.arg2]; }
        else if (q.op == "=" || q.op == "param" || q.op == "ifFalse") ++uses[q.arg1];
    }
    bool ch = false;
    std::vector<Quad> out;
    for (auto& q : code) {
        if ((isArith(q) || q.op == "=") && isTemp(q.result) && uses[q.result] == 0) {
            ch = true; ++optCount; continue;
        }
        out.push_back(q);
    }
    code.swap(out);
    return ch;
}

// 8. goto L directly followed by L:  -> goto removed
bool CodeGenerator::redundantGotoPass() {
    bool ch = false;
    std::vector<Quad> out;
    for (size_t i = 0; i < code.size(); ++i) {
        if (code[i].op == "goto" && i + 1 < code.size() &&
            code[i + 1].op == "label" && code[i].arg1 == code[i + 1].arg1) {
            ch = true; ++optCount; continue;
        }
        out.push_back(code[i]);
    }
    code.swap(out);
    return ch;
}

// 9. Labels that no jump refers to are removed.
bool CodeGenerator::unusedLabelPass() {
    std::unordered_set<std::string> used;
    for (const auto& q : code) {
        if (q.op == "goto")    used.insert(q.arg1);
        if (q.op == "ifFalse") used.insert(q.arg2);
    }
    bool ch = false;
    std::vector<Quad> out;
    for (auto& q : code) {
        if (q.op == "label" && !used.count(q.arg1)) { ch = true; ++optCount; continue; }
        out.push_back(q);
    }
    code.swap(out);
    return ch;
}
