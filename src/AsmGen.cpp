#include "AsmGen.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <sys/wait.h>
#include <unistd.h>

// ======================================================================
//  helpers
// ======================================================================
bool AsmGenerator::isLiteral(const std::string& s) {
    if (s.empty()) return false;
    size_t i = (s[0] == '-') ? 1 : 0;
    if (i >= s.size()) return false;
    for (; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

std::string AsmGenerator::var(const std::string& name)   { return "citu_v_" + name + "(%rip)"; }
std::string AsmGenerator::label(const std::string& l)    { return ".Lcitu_" + l; }
std::string AsmGenerator::operand(const std::string& s)  { return isLiteral(s) ? "$" + s : var(s); }

void AsmGenerator::emit(const std::string& line) { asmText += line; asmText += "\n"; }

// ======================================================================
//  instruction selection  (one quadruple -> a few x86-64 instructions)
// ======================================================================
void AsmGenerator::emitQuad(const Quad& q) {
    emit("    # " + q.toTAC());     // the three-address code as a comment

    if (q.op == "label") { emit(label(q.arg1) + ":"); return; }
    if (q.op == "goto")  { emit("    jmp " + label(q.arg1)); return; }

    if (q.op == "ifFalse") {                       // ifFalse c goto L
        emit("    movl " + operand(q.arg1) + ", %eax");
        emit("    cmpl $0, %eax");
        emit("    je " + label(q.arg2));
        return;
    }
    if (q.op == "=") {                             // x = y
        emit("    movl " + operand(q.arg1) + ", %eax");
        emit("    movl %eax, " + var(q.result));
        return;
    }
    if (q.op == "+" || q.op == "*" || q.op == ">") {
        emit("    movl " + operand(q.arg1) + ", %eax");
        emit("    movl " + operand(q.arg2) + ", %ecx");
        if (q.op == "+")      emit("    addl %ecx, %eax");
        else if (q.op == "*") emit("    imull %ecx, %eax");
        else {                                     // signed comparison, result 0 / 1
            emit("    cmpl %ecx, %eax");
            emit("    setg %al");
            emit("    movzbl %al, %eax");
        }
        emit("    movl %eax, " + var(q.result));
        return;
    }
    if (q.op == "param") {                         // the only call is likho(x): 1 argument
        emit("    movl " + operand(q.arg1) + ", %esi");   // 2nd argument of printf
        return;
    }
    if (q.op == "call") {                          // call likho, 1
        if (q.arg1 == "likho") {
            emit("    leaq .Lcitu_fmt(%rip), %rdi");      // 1st argument: format string
            emit("    xorl %eax, %eax");                  // no vector registers used
            emit("    call printf@PLT");
        }
        return;
    }
}

std::string AsmGenerator::generate(const std::vector<Quad>& code,
                                   const std::unordered_set<std::string>& temps,
                                   const std::unordered_set<std::string>& userVars) {
    asmText.clear();

    // storage for every variable / temporary (sorted -> identical output every run)
    std::set<std::string> names(userVars.begin(), userVars.end());
    names.insert(temps.begin(), temps.end());
    for (const auto& q : code) {
        auto add = [&](const std::string& s) { if (!s.empty() && !isLiteral(s)) names.insert(s); };
        if (q.op == "+" || q.op == "*" || q.op == ">") { add(q.arg1); add(q.arg2); add(q.result); }
        else if (q.op == "=") { add(q.arg1); add(q.result); }
        else if (q.op == "param" || q.op == "ifFalse") add(q.arg1);
    }

    emit("    .file \"citu_program\"");
    emit("    .text");
    emit("    .globl main");
    emit("    .type main, @function");
    emit("main:");
    emit("    pushq %rbp");                 // after this push %rsp is 16-byte aligned,
    emit("    movq %rsp, %rbp");            // as the System V ABI requires at `call`

    for (const auto& q : code) emitQuad(q);

    emit("    xorl %eax, %eax");            // return 0
    emit("    popq %rbp");
    emit("    ret");
    emit("    .size main, .-main");
    emit("");
    emit("    .section .rodata");
    emit(".Lcitu_fmt:");
    emit("    .string \"%d\\n\"");
    emit("");
    emit("    .bss");
    emit("    .align 4");
    for (const auto& n : names) {
        emit("citu_v_" + n + ":");
        emit("    .zero 4");                // unassigned variables read as 0
    }
    emit("");
    emit("    .section .note.GNU-stack,\"\",@progbits");   // non-executable stack
    return asmText;
}

// ======================================================================
//  assembler + linker stages (run gcc without a shell)
// ======================================================================
static std::string runTool(const std::vector<std::string>& args) {
    int fd[2];
    if (pipe(fd) != 0) return "cannot create pipe";
    pid_t pid = fork();
    if (pid < 0) return "cannot fork";
    if (pid == 0) {
        dup2(fd[1], STDOUT_FILENO);
        dup2(fd[1], STDERR_FILENO);
        close(fd[0]); close(fd[1]);
        std::vector<char*> argv;
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(fd[1]);
    std::string out;
    char buf[512];
    ssize_t n;
    while ((n = read(fd[0], buf, sizeof(buf))) > 0) out.append(buf, static_cast<size_t>(n));
    close(fd[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127 && out.empty())
        return "cannot run '" + args[0] + "' (is it installed?)";
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return args[0] + " failed:\n" + out;
    return "";
}

std::string assembleObject(const std::string& asmSource, const std::string& objPath) {
    char tmpl[] = "/tmp/citu_XXXXXX.s";
    int fd = mkstemps(tmpl, 2);
    if (fd < 0) return "cannot create a temporary assembly file in /tmp";
    std::string sPath = tmpl;
    ssize_t total = 0, len = static_cast<ssize_t>(asmSource.size());
    while (total < len) {
        ssize_t w = write(fd, asmSource.data() + total, static_cast<size_t>(len - total));
        if (w <= 0) { close(fd); unlink(sPath.c_str()); return "cannot write the temporary assembly file"; }
        total += w;
    }
    close(fd);
    std::string err = runTool({"gcc", "-c", "-o", objPath, sPath});
    unlink(sPath.c_str());
    return err;
}

std::string linkExecutable(const std::string& objPath, const std::string& exePath) {
    return runTool({"gcc", "-no-pie", "-o", exePath, objPath});
}
