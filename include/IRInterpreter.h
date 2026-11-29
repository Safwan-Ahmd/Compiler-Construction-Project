#ifndef IRINTERPRETER_H
#define IRINTERPRETER_H

#include "CodeGen.h"
#include <cstdint>
#include <string>
#include <vector>

// Executes the generated quadruples. Used to VERIFY the code generator
// (`./citu prog.citu --run`): the printed values must equal what the Citu
// program means. Arithmetic is 32-bit two's-complement (wraps on overflow);
// variables that were never assigned read as 0.
struct RunResult {
    std::vector<int32_t> output;   // values passed to likho, in order
    bool ok = true;
    std::string error;             // set when ok == false
};

RunResult runIR(const std::vector<Quad>& code, long maxSteps = 5000000);

#endif
