#include "Optimizer.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <unordered_map>

// ======================================================================
//  helpers
// ======================================================================
bool Optimizer::isLiteral(const std::string& s) {
    if (s.empty()) return false;
    size_t i = (s[0] == '-') ? 1 : 0;
    if (i >= s.size()) return false;
    for (; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

long long Optimizer::toLong(const std::string& s) {
    return std::strtoll(s.c_str(), nullptr, 10);
}

static bool isArith(const Quad& q) { return q.op == "+" || q.op == "*" || q.op == ">"; }
static bool isCommutative(const std::string& op) { return op == "+" || op == "*"; }
// instructions that end / start a basic block
static bool isControl(const Quad& q) { return q.op == "label" || q.op == "goto" || q.op == "ifFalse"; }

// calls f(name) for every operand the instruction READS
template <class F>
static void forEachRead(const Quad& q, F f) {
    if (isArith(q)) { f(q.arg1); f(q.arg2); }
    else if (q.op == "=" || q.op == "param" || q.op == "ifFalse") f(q.arg1);
}

static bool writes(const Quad& q, const std::string& name) {
    return !q.result.empty() && q.result == name;
}
static bool reads(const Quad& q, const std::string& name) {
    bool r = false;
    forEachRead(q, [&](const std::string& s) { if (s == name) r = true; });
    return r;
}

// ======================================================================
//  driver
// ======================================================================
int Optimizer::run(std::vector<Quad>& code, OptLevel level,
                   const std::unordered_set<std::string>& tempNames) {
    count = 0;
    temps = tempNames;
    if (level == OptLevel::None) return 0;

    // Repeat everything until a full round changes nothing.
    for (int round = 0; round < 100; ++round) {
        bool ch = false;
        // Optimizer 1
        ch |= constantFold(code);
        ch |= algebraic(code);
        ch |= propagation(code);
        ch |= constantBranch(code);
        ch |= unreachable(code);
        ch |= mergeTempCopy(code);
        ch |= deadTemps(code);
        ch |= redundantJump(code);
        ch |= unusedLabels(code);
        // Optimizer 2
        if (level >= OptLevel::Opt2) {
            ch |= strengthReduce(code);
            ch |= commonSubexpr(code);
            ch |= jumpThread(code);
        }
        if (!ch) break;
    }
    return count;
}

// ======================================================================
//  Optimizer 1
// ======================================================================

// 2 + 3 -> 5.  32-bit wrap-around, same as the run-time (IRInterpreter).
bool Optimizer::constantFold(std::vector<Quad>& code) {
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
            ++count; ch = true;
        }
    }
    return ch;
}

// x+0, 0+x -> x ; x*1, 1*x -> x ; x*0, 0*x -> 0 ; x>x -> 0
bool Optimizer::algebraic(std::vector<Quad>& code) {
    bool ch = false;
    auto toCopy = [&](Quad& q, const std::string& v) {
        q.op = "="; q.arg1 = v; q.arg2.clear(); ++count; ch = true;
    };
    for (auto& q : code) {
        if (q.op == "+") {
            if (q.arg2 == "0")      toCopy(q, q.arg1);
            else if (q.arg1 == "0") toCopy(q, q.arg2);
        } else if (q.op == "*") {
            if (q.arg1 == "0" || q.arg2 == "0") toCopy(q, "0");
            else if (q.arg2 == "1") toCopy(q, q.arg1);
            else if (q.arg1 == "1") toCopy(q, q.arg2);
        } else if (q.op == ">") {
            if (q.arg1 == q.arg2) toCopy(q, "0");
        }
    }
    return ch;
}

// Copy / constant propagation inside a basic block.
//   known[x] = v   means "x currently holds the same value as v" (v = number or name).
// Facts are dropped at every label / goto (control may arrive from elsewhere)
// and whenever x or v is reassigned. ifFalse only reads, and its fall-through
// path is a continuation of the same block, so facts survive it.
// Also removes self copies  x = x.
bool Optimizer::propagation(std::vector<Quad>& code) {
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
        if (it != known.end() && it->second != s) { s = it->second; ++count; ch = true; }
    };

    std::vector<Quad> out;
    for (auto& q : code) {
        if (q.op == "label" || q.op == "goto") { known.clear(); out.push_back(q); continue; }

        if (isArith(q)) { subst(q.arg1); subst(q.arg2); }
        else if (q.op == "=" || q.op == "param" || q.op == "ifFalse") subst(q.arg1);

        if (q.op == "=" && q.arg1 == q.result) { ++count; ch = true; continue; }   // x = x

        if (!q.result.empty()) {
            kill(q.result);
            if (q.op == "=") known[q.result] = q.arg1;
        }
        out.push_back(q);
    }
    code.swap(out);
    return ch;
}

// t = a op b ; ... ; x = t   ->   x = a op b ; ...
// Only when t is a compiler temporary that is defined once and read only by
// that copy, and nothing in between touches x or ends the basic block.
bool Optimizer::mergeTempCopy(std::vector<Quad>& code) {
    std::unordered_map<std::string, int> uses, defs;
    for (const auto& q : code) {
        forEachRead(q, [&](const std::string& s) { ++uses[s]; });
        if (!q.result.empty()) ++defs[q.result];
    }

    bool ch = false;
    std::vector<bool> removed(code.size(), false);
    for (size_t i = 0; i < code.size(); ++i) {
        const Quad& cp = code[i];
        if (cp.op != "=" || !isTemp(cp.arg1) || uses[cp.arg1] != 1 || defs[cp.arg1] != 1) continue;
        // walk back to the definition of the temporary
        for (size_t k = i; k-- > 0;) {
            if (removed[k]) continue;
            Quad& d = code[k];
            if (writes(d, cp.arg1)) {
                if (isArith(d) || d.op == "=") {
                    d.result = cp.result;
                    removed[i] = true;
                    ++count; ch = true;
                }
                break;
            }
            // anything that could make the earlier write to x visible/wrong
            if (isControl(d) || reads(d, cp.result) || writes(d, cp.result)) break;
        }
    }
    if (ch) {
        std::vector<Quad> out;
        for (size_t i = 0; i < code.size(); ++i) if (!removed[i]) out.push_back(code[i]);
        code.swap(out);
    }
    return ch;
}

// ifFalse <number> goto L :  true -> removed ; false -> goto L
bool Optimizer::constantBranch(std::vector<Quad>& code) {
    bool ch = false;
    std::vector<Quad> out;
    for (const auto& q : code) {
        if (q.op == "ifFalse" && isLiteral(q.arg1)) {
            if (toLong(q.arg1) == 0) out.push_back({"goto", q.arg2, "", ""});
            ++count; ch = true;
            continue;
        }
        out.push_back(q);
    }
    if (ch) code.swap(out);
    return ch;
}

// Code between an unconditional goto and the next label can never run.
bool Optimizer::unreachable(std::vector<Quad>& code) {
    bool ch = false, dead = false;
    std::vector<Quad> out;
    for (const auto& q : code) {
        if (q.op == "label") dead = false;
        if (dead) { ++count; ch = true; continue; }
        out.push_back(q);
        if (q.op == "goto") dead = true;
    }
    if (ch) code.swap(out);
    return ch;
}

// A compiler temporary that nobody reads is deleted (user variables never are).
bool Optimizer::deadTemps(std::vector<Quad>& code) {
    std::unordered_map<std::string, int> uses;
    for (const auto& q : code) forEachRead(q, [&](const std::string& s) { ++uses[s]; });
    bool ch = false;
    std::vector<Quad> out;
    for (const auto& q : code) {
        if ((isArith(q) || q.op == "=") && isTemp(q.result) && uses[q.result] == 0) {
            ++count; ch = true; continue;
        }
        out.push_back(q);
    }
    if (ch) code.swap(out);
    return ch;
}

// goto L ; L:   and   ifFalse c goto L ; L:   jump to the very next instruction.
bool Optimizer::redundantJump(std::vector<Quad>& code) {
    bool ch = false;
    std::vector<Quad> out;
    for (size_t i = 0; i < code.size(); ++i) {
        if (code[i].op == "goto" || code[i].op == "ifFalse") {
            const std::string& target = (code[i].op == "goto") ? code[i].arg1 : code[i].arg2;
            size_t j = i + 1;
            bool hit = false;
            while (j < code.size() && code[j].op == "label") {   // several labels may follow
                if (code[j].arg1 == target) { hit = true; break; }
                ++j;
            }
            if (hit) { ++count; ch = true; continue; }
        }
        out.push_back(code[i]);
    }
    if (ch) code.swap(out);
    return ch;
}

// Labels that no jump refers to are removed.
bool Optimizer::unusedLabels(std::vector<Quad>& code) {
    std::unordered_set<std::string> targets;
    for (const auto& q : code) {
        if (q.op == "goto")    targets.insert(q.arg1);
        if (q.op == "ifFalse") targets.insert(q.arg2);
    }
    bool ch = false;
    std::vector<Quad> out;
    for (const auto& q : code) {
        if (q.op == "label" && !targets.count(q.arg1)) { ++count; ch = true; continue; }
        out.push_back(q);
    }
    if (ch) code.swap(out);
    return ch;
}

// ======================================================================
//  Optimizer 2
// ======================================================================

// Local common subexpression elimination (value reuse inside a basic block).
//   avail: (op, a, b) -> name that currently holds that value.
// A repeated expression becomes a copy of the holder. Entries die when an
// operand or the holder is reassigned, and at every label / goto / ifFalse.
// Holders may be temporaries or user variables (so  c = a+b ; d = a+b  gives  d = c).
bool Optimizer::commonSubexpr(std::vector<Quad>& code) {
    struct Entry { std::string op, a, b, holder; };
    std::vector<Entry> avail;
    bool ch = false;

    auto canon = [](const Quad& q) {
        std::string a = q.arg1, b = q.arg2;
        if (isCommutative(q.op) && b < a) std::swap(a, b);
        return std::make_pair(a, b);
    };

    for (auto& q : code) {
        if (isControl(q)) { avail.clear(); continue; }

        if (isArith(q)) {
            auto key = canon(q);
            auto it = std::find_if(avail.begin(), avail.end(), [&](const Entry& e) {
                return e.op == q.op && e.a == key.first && e.b == key.second;
            });
            if (it != avail.end() && it->holder != q.result) {
                q.op = "="; q.arg1 = it->holder; q.arg2.clear();
                ++count; ch = true;
            }
            // a new value is written to q.result: forget everything that depends on it
            avail.erase(std::remove_if(avail.begin(), avail.end(), [&](const Entry& e) {
                return e.holder == q.result || e.a == q.result || e.b == q.result;
            }), avail.end());
            // remember the expression (not when the result is one of its own operands)
            if (isArith(q) && q.result != key.first && q.result != key.second)
                avail.push_back({q.op, key.first, key.second, q.result});
        } else if (!q.result.empty()) {
            avail.erase(std::remove_if(avail.begin(), avail.end(), [&](const Entry& e) {
                return e.holder == q.result || e.a == q.result || e.b == q.result;
            }), avail.end());
        }
    }
    return ch;
}

// x * 2  /  2 * x   ->   x + x
bool Optimizer::strengthReduce(std::vector<Quad>& code) {
    bool ch = false;
    for (auto& q : code) {
        if (q.op != "*") continue;
        if (q.arg2 == "2" && !isLiteral(q.arg1))      { q.op = "+"; q.arg2 = q.arg1; ++count; ch = true; }
        else if (q.arg1 == "2" && !isLiteral(q.arg2)) { q.op = "+"; q.arg1 = q.arg2; ++count; ch = true; }
    }
    return ch;
}

// goto L1 ... L1: goto L2   ->   goto L2   (also for ifFalse targets)
bool Optimizer::jumpThread(std::vector<Quad>& code) {
    std::unordered_map<std::string, size_t> labelAt;
    for (size_t i = 0; i < code.size(); ++i)
        if (code[i].op == "label") labelAt[code[i].arg1] = i;

    bool ch = false;
    for (auto& q : code) {
        if (q.op != "goto" && q.op != "ifFalse") continue;
        std::string& target = (q.op == "goto") ? q.arg1 : q.arg2;
        std::unordered_set<std::string> seen;
        while (labelAt.count(target) && !seen.count(target)) {
            seen.insert(target);
            size_t j = labelAt[target] + 1;
            while (j < code.size() && code[j].op == "label") ++j;   // skip stacked labels
            if (j < code.size() && code[j].op == "goto" && code[j].arg1 != target) {
                target = code[j].arg1;
                ++count; ch = true;
            } else break;
        }
    }
    return ch;
}
