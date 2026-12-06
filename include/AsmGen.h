#ifndef ASMGEN_H
#define ASMGEN_H

#include "CodeGen.h"
#include <string>
#include <unordered_set>
#include <vector>

// Phase 6 - Executable generation and linker.
//
//   AsmGenerator   quadruples  ->  x86-64 System V assembly (AT&T syntax, GNU as)
//   assembleObject assembly    ->  relocatable object file (.o)      [assembler]
//   linkExecutable object      ->  native Linux executable           [linker]
//
// Every Citu variable and temporary is a 32-bit static variable in .bss. Its
// assembler symbol is "citu_v_<name>", so a Citu variable called main, puts,
// exit or write can never clash with a C library symbol; labels become
// ".Lcitu_<label>" (local). likho(x) calls printf("%d\n", x).
// Arithmetic is 32-bit two's complement, exactly like the IR interpreter.
class AsmGenerator {
public:
    // Returns the complete assembly source. `temps` / `userVars` name the
    // compiler temporaries and the declared variables (all get storage).
    std::string generate(const std::vector<Quad>& code,
                         const std::unordered_set<std::string>& temps,
                         const std::unordered_set<std::string>& userVars);

private:
    std::string asmText;

    void emit(const std::string& line);
    void emitQuad(const Quad& q);
    static bool isLiteral(const std::string& s);
    static std::string var(const std::string& name);     // citu_v_x(%rip)
    static std::string operand(const std::string& s);    // $5  or  citu_v_x(%rip)
    static std::string label(const std::string& l);      // .Lcitu_L1
};

// Both functions return "" on success, otherwise an error message.
// They run `gcc` directly (no shell), so file names with spaces/quotes are safe.

// Assembler stage:  gcc -c  (runs GNU as)
std::string assembleObject(const std::string& asmSource, const std::string& objPath);

// Linker stage:  gcc  (runs ld with the C runtime + libc)  object -> executable.
std::string linkExecutable(const std::string& objPath, const std::string& exePath);

#endif
