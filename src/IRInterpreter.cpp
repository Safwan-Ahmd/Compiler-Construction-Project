#include "IRInterpreter.h"
#include <cctype>
#include <cstdlib>
#include <unordered_map>

namespace {
bool isLiteral(const std::string& s) {
    if (s.empty()) return false;
    size_t i = (s[0] == '-') ? 1 : 0;
    return i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]));
}
}

RunResult runIR(const std::vector<Quad>& code, long maxSteps) {
    RunResult res;
    std::unordered_map<std::string, size_t> labels;
    for (size_t i = 0; i < code.size(); ++i)
        if (code[i].op == "label") labels[code[i].arg1] = i;

    std::unordered_map<std::string, int32_t> mem;     // variables and temporaries
    auto val = [&](const std::string& s) -> int32_t {
        if (isLiteral(s)) return static_cast<int32_t>(std::strtoll(s.c_str(), nullptr, 10));
        auto it = mem.find(s);
        return it == mem.end() ? 0 : it->second;
    };

    std::vector<int32_t> pending;                     // arguments pushed by 'param'
    long steps = 0;
    size_t pc = 0;
    while (pc < code.size()) {
        if (++steps > maxSteps) {
            res.ok = false;
            res.error = "step limit exceeded (possible infinite loop)";
            return res;
        }
        const Quad& q = code[pc];
        size_t next = pc + 1;

        if (q.op == "+" || q.op == "*" || q.op == ">") {
            uint32_t a = static_cast<uint32_t>(val(q.arg1));
            uint32_t b = static_cast<uint32_t>(val(q.arg2));
            int32_t r;
            if (q.op == "+")      r = static_cast<int32_t>(a + b);      // wraps, no UB
            else if (q.op == "*") r = static_cast<int32_t>(a * b);
            else                  r = (static_cast<int32_t>(a) > static_cast<int32_t>(b)) ? 1 : 0;
            mem[q.result] = r;
        } else if (q.op == "=") {
            mem[q.result] = val(q.arg1);
        } else if (q.op == "param") {
            pending.push_back(val(q.arg1));
        } else if (q.op == "call") {
            if (q.arg1 == "likho") {
                for (int32_t v : pending) res.output.push_back(v);
            }
            pending.clear();
        } else if (q.op == "ifFalse") {
            if (val(q.arg1) == 0) {
                auto it = labels.find(q.arg2);
                if (it == labels.end()) { res.ok = false; res.error = "unknown label " + q.arg2; return res; }
                next = it->second;
            }
        } else if (q.op == "goto") {
            auto it = labels.find(q.arg1);
            if (it == labels.end()) { res.ok = false; res.error = "unknown label " + q.arg1; return res; }
            next = it->second;
        }
        // "label" is a no-op
        pc = next;
    }
    return res;
}
