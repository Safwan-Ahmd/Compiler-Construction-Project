#include "Lexer.h"
#include "Parser.h"
#include "Semantic.h"
#include "CodeGen.h"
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
              << "  --opt        Generate slightly optimized IR (Phase 4 Part 2)\n"
              << "  (default)    Print everything + success / error summary\n"
              << "  -o <prefix>  Also write <prefix>.tokens .ast .sym .ir .quad\n"
              << "Exit code: 0 = accepted (warnings allowed), 1 = error.\n";
}

int main(int argc, char* argv[]) {
    if (argc < 2) { printUsage(argv[0]); return 1; }

    std::string filename = argv[1];
    bool showTokens = false, showAST = false, showSym = false, showIR = false, showQuad = false, showRun = false, doOpt = false;
    std::string outPrefix;

    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--tokens") showTokens = true;
        else if (arg == "--ast") showAST = true;
        else if (arg == "--sym") showSym = true;
        else if (arg == "--ir")  showIR  = true;
        else if (arg == "--quad") showQuad = true;
        else if (arg == "--run") showRun = true;
        else if (arg == "--opt") doOpt = true;
        else if (arg == "-o" && i + 1 < argc) outPrefix = argv[++i];
        else {
            std::cerr << "Unknown or incomplete option: " << arg << "\n";
            printUsage(argv[0]);
            return 1;
        }
    }
    bool explicitFlag = showTokens || showAST || showSym || showIR || showQuad || showRun;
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
    if (doOpt)
        gen.generateOptimized(*ast);
    else
        gen.generate(*ast);
    std::string irText = gen.dump();

    std::string quadText = gen.dumpQuads();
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

    if (showRun) {
        RunResult rr = runIR(gen.instructions());
        if (others || showIR || showQuad) std::cout << "\n=== Program Output ===\n";
        for (int32_t v : rr.output) std::cout << v << "\n";
        if (!rr.ok) { std::cerr << "Runtime error: " << rr.error << "\n"; return 1; }
    }

    if (!explicitFlag) {
        std::cout << "\n=== Result ===\n"
                  << "Lexing     : OK\n"
                  << "Parsing    : OK\n"
                  << "Semantics  : OK (" << sema.warningCount() << " warning(s))\n"
                  << "Code Gen   : OK (" << gen.instructions().size() << " instructions"
                  << (doOpt ? (", " + std::to_string(gen.optimizationsApplied()) + " opts") : "")
                  << ")\n"
                  << "Program accepted by the Citu compiler front end.\n";
    }
    return 0;
}
