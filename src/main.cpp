#include "Lexer.h"
#include "Parser.h"
#include "Semantic.h"
#include "CodeGen.h"
#include "Optimizer.h"
#include "AsmGen.h"
#include <cstdlib>
#include <unistd.h>
#include "IRInterpreter.h"
#include "AST.h"
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>

static bool readFile(const std::string& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return false;
    std::stringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

static bool writeFile(const std::string& path, const std::string& text) {
    std::ofstream f(path);
    if (!f.is_open()) {
        std::cerr << "Error: cannot write '" << path << "' (does the directory exist?)\n";
        return false;
    }
    f << text;
    return true;
}

static void printUsage(const char* prog) {
    std::cout << "Usage: " << prog << " <source.citu> [options]\n"
              << "  --tokens     Print only the token stream\n"
              << "  --ast        Print only the Abstract Syntax Tree\n"
              << "  --sym        Print only the symbol table\n"
              << "  --ir         Print only the three-address code (IR)\n"
              << "  --quad       Print only the quadruple form of the IR\n"
              << "  --run        Execute the IR and print the program's output (verification)\n"
              << "  --opt        Same as --opt2 (Phase 5 full optimizer)\n"
              << "  --opt1       Optimizer 1: local / basic-block opts (Phase 5)\n"
              << "  --opt2       Optimizer 2: CSE, strength reduction, jump threading (Phase 5)\n"
              << "  --asm        Print x86-64 assembly (Phase 6)\n"
              << "  --obj <path> Assemble to an object file (.o) at <path> (Phase 6 assembler)\n"
              << "  --exe <path> Assemble + link a native executable at <path> (Phase 6 linker)\n"
              << "  (default)    Print everything + success / error summary\n"
              << "  -o <prefix>  Also write <prefix>.tokens .ast .sym .ir .quad\n"
              << "Exit code: 0 = accepted (warnings allowed), 1 = error.\n";
}

int main(int argc, char* argv[]) {
    if (argc < 2) { printUsage(argv[0]); return 1; }

    std::string filename = argv[1];
    bool showTokens = false, showAST = false, showSym = false, showIR = false, showQuad = false, showRun = false, showAsm = false;
    OptLevel optLevel = OptLevel::None;
    std::string exePath, objPath;

    std::string outPrefix;

    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--tokens") showTokens = true;
        else if (arg == "--ast") showAST = true;
        else if (arg == "--sym") showSym = true;
        else if (arg == "--ir")  showIR  = true;
        else if (arg == "--quad") showQuad = true;
        else if (arg == "--run") showRun = true;
        else if (arg == "--opt")  optLevel = OptLevel::Opt2;
        else if (arg == "--opt1") optLevel = OptLevel::Opt1;
        else if (arg == "--opt2") optLevel = OptLevel::Opt2;
        else if (arg == "--asm") showAsm = true;
        else if (arg == "--exe" && i + 1 < argc) exePath = argv[++i];
        else if (arg == "--obj" && i + 1 < argc) objPath = argv[++i];
        else if (arg == "-o" && i + 1 < argc) outPrefix = argv[++i];
        else {
            std::cerr << "Unknown or incomplete option: " << arg << "\n";
            printUsage(argv[0]);
            return 1;
        }
    }
    bool explicitFlag = showTokens || showAST || showSym || showIR || showQuad || showRun || showAsm || !exePath.empty() || !objPath.empty();
    if (!explicitFlag) {
        showTokens = true; showAST = true; showSym = true; showIR = true;
    }

    std::string source;
    if (!readFile(filename, source)) {
        std::cerr << "Error: cannot open file '" << filename << "'\n";
        return 1;
    }

    // ---------- 1. Lexer ----------
    Lexer lexer(source);
    std::vector<Token> tokens = lexer.tokenize();

    std::ostringstream tokText;
    for (const auto& t : tokens) tokText << formatTokenLine(t) << "\n";

    if (showTokens) std::cout << "=== Token Stream ===\n" << tokText.str();
    if (!outPrefix.empty() && !writeFile(outPrefix + ".tokens", tokText.str())) return 1;

    if (lexer.hadError()) {
        std::cerr << "\n=== Lexer Errors ===\n";
        for (const auto& e : lexer.getErrors()) std::cerr << e << "\n";
        std::cerr << "\nLexing FAILED.\n";
        return 1;
    }

    // ---------- 2. Parser ----------
    Parser parser(tokens);
    auto ast = parser.parse();

    if (parser.hadError()) {
        std::cerr << "\n=== Parser Errors ===\n";
        for (const auto& e : parser.getErrors()) std::cerr << e << "\n";
        std::cerr << "\nParsing FAILED.\n";
        return 1;
    }

    std::ostringstream astText;
    ast->print(astText);

    if (showAST) {
        if (showTokens) std::cout << "\n";
        std::cout << "=== Abstract Syntax Tree ===\n" << astText.str();
    }
    if (!outPrefix.empty() && !writeFile(outPrefix + ".ast", astText.str())) return 1;

    // ---------- 3. Semantic Analyzer ----------
    SemanticAnalyzer sema;
    sema.analyze(*ast);

    if (showSym) {
        if (showTokens || showAST) std::cout << "\n";
        std::cout << "=== Symbol Table ===\n" << sema.symbols().dump();
    }
    if (!outPrefix.empty() && !writeFile(outPrefix + ".sym", sema.symbols().dump())) return 1;

    if (!sema.diagnostics().empty()) {
        std::cerr << "\n=== Semantic Diagnostics ===\n";
        for (const auto& d : sema.formattedDiagnostics()) std::cerr << d << "\n";
    }
    if (sema.hadError()) {
        std::cerr << "\nSemantic analysis FAILED (" << sema.errorCount() << " error(s), "
                  << sema.warningCount() << " warning(s)).\n";
        return 1;
    }

    // ---------- 4. Code Generation (Three-Address Code) ----------
    CodeGenerator gen;
    gen.generate(*ast);

    // ---------- 5. Optimizer (Phase 5: Opt1 / Opt2) ----------
    // Work on a mutable copy of the instruction list.
    std::vector<Quad> ir = gen.instructions();
    Optimizer optimizer;
    int nOpts = optimizer.run(ir, optLevel, gen.temporaries());

    // Rebuild dump text from (possibly optimized) IR
    std::string irText;
    std::string quadText;
    for (const auto& q : ir) {
        irText   += q.toTAC() + "\n";
        quadText += q.toQuad() + "\n";
    }


    // quadText already built above
    bool others = showTokens || showAST || showSym;
    if (showIR) {
        if (others) std::cout << "\n";
        std::cout << "=== Three-Address Code (IR) ===\n" << irText;
    }
    if (showQuad) {
        if (others || showIR) std::cout << "\n";
        std::cout << "=== Quadruples ===\n" << quadText;
    }
    if (!outPrefix.empty() && (!writeFile(outPrefix + ".ir", irText) ||
                               !writeFile(outPrefix + ".quad", quadText))) return 1;


    // ---------- 6. Executable generation + linker (Phase 6) ----------
    std::unordered_set<std::string> userVars;
    for (const auto& e : sema.symbols().entries())
        userVars.insert(e.name);

    AsmGenerator asmGen;
    std::string asmText = asmGen.generate(ir, gen.temporaries(), userVars);

    if (showAsm) {
        if (showTokens || showAST || showSym || showIR || showQuad) std::cout << "\n";
        std::cout << "=== x86-64 Assembly ===\n" << asmText;
    }
    if (!outPrefix.empty())
        writeFile(outPrefix + ".s", asmText);

    if (!objPath.empty() || !exePath.empty()) {
        // stage 1: assembler  (.s -> .o)      stage 2: linker  (.o -> executable)
        std::string obj = objPath;
        bool tempObj = false;
        if (obj.empty()) {
            char tmpl[] = "/tmp/citu_XXXXXX.o";
            int fd = mkstemps(tmpl, 2);
            if (fd < 0) { std::cerr << "Assembler error: cannot create a temporary object file\n"; return 1; }
            close(fd);
            obj = tmpl; tempObj = true;
        }
        std::string err = assembleObject(asmText, obj);
        if (!err.empty()) {
            std::cerr << "Assembler error: " << err << "\n";
            if (tempObj) unlink(obj.c_str());
            return 1;
        }
        if (!objPath.empty()) std::cout << "Object file written: " << objPath << "\n";
        if (!exePath.empty()) {
            err = linkExecutable(obj, exePath);
            if (tempObj) unlink(obj.c_str());
            if (!err.empty()) { std::cerr << "Linker error: " << err << "\n"; return 1; }
            std::cout << "Executable written: " << exePath << "\n";
        }
    }

    if (showRun) {
        RunResult rr = runIR(ir);
        if (others || showIR || showQuad) std::cout << "\n=== Program Output ===\n";
        for (int32_t v : rr.output) std::cout << v << "\n";
        if (!rr.ok) { std::cerr << "Runtime error: " << rr.error << "\n"; return 1; }
    }

    if (!explicitFlag) {
        std::cout << "\n=== Result ===\n"
                  << "Lexing     : OK\n"
                  << "Parsing    : OK\n"
                  << "Semantics  : OK (" << sema.warningCount() << " warning(s))\n"
                  << "Code Gen   : OK (" << ir.size() << " instructions"
                  << (optLevel != OptLevel::None
                        ? (", " + std::to_string(nOpts) + " opts @ level "
                           + std::to_string(static_cast<int>(optLevel)))
                        : "")
                  << ")\n"
                  << (showAsm || !exePath.empty() || !objPath.empty() ? "Asm/Link  : OK\n" : "")
                  << "Program accepted by the Citu compiler front end.\n";
    }
    return 0;
}
