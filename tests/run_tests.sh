#!/bin/sh
# Usage: sh tests/run_tests.sh      (run from the project root after `make`)
BIN=./citu
pass=0; fail=0
mkdir -p out
ok()  { echo "PASS  $1"; pass=$((pass+1)); }
bad() { echo "FAIL  $1  ($2)"; fail=$((fail+1)); }

# 1. valid programs: accepted, AST / symbol table match expected files (if present)
for f in tests/valid/*.citu; do
    n=$(basename "$f" .citu)
    if ! $BIN "$f" -o "out/$n" >/dev/null 2>out/$n.err; then bad "valid/$n" "should be accepted"; continue; fi
    msg=""
    for ext in ast sym ir quad; do
        if [ -f "tests/expected/$n.$ext" ] && ! diff -q "tests/expected/$n.$ext" "out/$n.$ext" >/dev/null; then
            msg="$ext differs from tests/expected/$n.$ext"
        fi
    done
    [ -z "$msg" ] && ok "valid/$n" || bad "valid/$n" "$msg"
done
# assigned in both branches of if/else => no 'may be used' warning
if grep -q "may be used" out/assigned_both_branches.err; then bad "valid/assigned_both_branches" "unexpected warning"; else ok "valid/assigned_both_branches (no warning)"; fi

# 2. lexical / syntax errors: rejected
for f in tests/invalid/*.citu; do
    n=$(basename "$f" .citu)
    if $BIN "$f" >/dev/null 2>&1; then bad "invalid/$n" "should be rejected"; else ok "invalid/$n"; fi
done

# 3. semantic errors: rejected AND stderr contains the text in <name>.expect
for f in tests/semantic_invalid/*.citu; do
    n=$(basename "$f" .citu)
    if $BIN "$f" >/dev/null 2>out/$n.err; then bad "semantic_invalid/$n" "should be rejected"; continue; fi
    if grep -qF "$(cat tests/semantic_invalid/$n.expect)" out/$n.err; then ok "semantic_invalid/$n"; else bad "semantic_invalid/$n" "expected message not found"; fi
done

# 4. semantic warnings: accepted (exit 0) AND stderr contains <name>.expect
for f in tests/semantic_warn/*.citu; do
    n=$(basename "$f" .citu)
    if ! $BIN "$f" >/dev/null 2>out/$n.err; then bad "semantic_warn/$n" "warnings must not fail the build"; continue; fi
    if grep -qF "$(cat tests/semantic_warn/$n.expect)" out/$n.err; then ok "semantic_warn/$n"; else bad "semantic_warn/$n" "expected warning not found"; fi
done

# 5. code generation: running the generated IR must print exactly the expected values
for f in tests/run/*.citu; do
    n=$(basename "$f" .citu)
    if ! $BIN "$f" --run >out/$n.run 2>out/$n.runerr; then bad "run/$n" "compile or runtime error"; continue; fi
    if diff -q "tests/run/$n.out" "out/$n.run" >/dev/null; then ok "run/$n"; else bad "run/$n" "output differs from tests/run/$n.out"; fi
done

# 6. runtime error handling: an endless loop must be stopped, not hang
for f in tests/run_error/*.citu; do
    n=$(basename "$f" .citu)
    if $BIN "$f" --run >/dev/null 2>out/$n.runerr; then bad "run_error/$n" "should fail"; \
    elif grep -q "step limit" out/$n.runerr; then ok "run_error/$n"; else bad "run_error/$n" "expected step-limit message"; fi
done

# 7. Phase 5 - Optimizer 1 & 2
#    (a) --opt1 / --opt2 IR equals the expected IR (tests/opt/NAME.opt1.ir / .opt2.ir)
#    (b) the optimized program prints exactly what the unoptimized one prints
for f in tests/opt/*.citu; do
    n=$(basename "$f" .citu)
    for lvl in opt1 opt2; do
        $BIN "$f" --ir --$lvl 2>/dev/null | tail -n +2 >out/$n.$lvl.ir
        if diff -q "tests/opt/$n.$lvl.ir" "out/$n.$lvl.ir" >/dev/null; then ok "opt/$n ($lvl ir)"; else bad "opt/$n ($lvl ir)" "IR differs from tests/opt/$n.$lvl.ir"; fi
    done
done
# every program in tests/run and tests/opt: same output plain, --opt1, --opt2, --opt
for f in tests/run/*.citu tests/opt/*.citu; do
    n=$(basename "$f" .citu)
    $BIN "$f" --run >out/$n.plain 2>/dev/null
    for lvl in opt1 opt2 opt; do
        $BIN "$f" --run --$lvl >out/$n.$lvl.run 2>/dev/null
        if diff -q "out/$n.plain" "out/$n.$lvl.run" >/dev/null; then ok "same output $n (--$lvl)"; else bad "same output $n (--$lvl)" "output changed by --$lvl"; fi
    done
done
# plain mode must NOT optimize; Optimizer 2 must do more than Optimizer 1 (CSE)
$BIN tests/opt/const_fold.citu --ir | grep -q "t1 = 3 \\* 4" && ok "plain stays unoptimized" || bad "plain stays unoptimized" "default mode must not fold"
c1=$($BIN tests/opt/cse.citu --ir --opt1 | wc -l); c2=$($BIN tests/opt/cse.citu --ir --opt2 | wc -l)
[ "$c2" -lt "$c1" ] && ok "opt2 removes more than opt1 (cse)" || bad "opt2 removes more than opt1 (cse)" "opt1=$c1 lines, opt2=$c2 lines"

# 8. Phase 6 - assembly, object file and native executable (needs gcc)
if command -v gcc >/dev/null 2>&1; then
    # every runnable program: native executable prints exactly the expected output
    for f in tests/run/*.citu tests/opt/*.citu; do
        n=$(basename "$f" .citu); exp="${f%.citu}.out"
        for lvl in plain opt1 opt2; do
            flag="--$lvl"; [ "$lvl" = plain ] && flag=""
            if ! $BIN "$f" --exe "out/$n.$lvl.exe" $flag >/dev/null 2>out/$n.$lvl.err; then
                bad "exe $n ($lvl)" "assembler/linker failed"; continue
            fi
            timeout 10 "out/$n.$lvl.exe" >"out/$n.$lvl.exeout" 2>/dev/null; rc=$?
            if [ "$rc" -eq 0 ] && diff -q "$exp" "out/$n.$lvl.exeout" >/dev/null; then ok "exe $n ($lvl)"; else bad "exe $n ($lvl)" "exit $rc or output differs from $exp"; fi
        done
    done
    # assembly: deterministic, local labels, non-executable stack note, no libc symbol clash
    $BIN examples/prog3.citu --asm >out/asm1.txt 2>/dev/null; $BIN examples/prog3.citu --asm >out/asm2.txt 2>/dev/null
    diff -q out/asm1.txt out/asm2.txt >/dev/null && ok "asm output is deterministic" || bad "asm output is deterministic" "two runs differ"
    grep -q "note.GNU-stack" out/asm1.txt && ok "asm has .note.GNU-stack" || bad "asm has .note.GNU-stack" "missing"
    grep -q "\.Lcitu_L1:" out/asm1.txt && ok "asm uses local labels" || bad "asm uses local labels" "missing .Lcitu_L1"
    ! grep -q "subq" out/asm1.txt && ok "asm keeps the stack aligned" || bad "asm keeps the stack aligned" "unexpected subq"
    # object-file stage produces an ELF relocatable
    $BIN examples/prog1.citu --obj out/prog1.o >/dev/null 2>&1
    [ "$(head -c 4 out/prog1.o 2>/dev/null | tail -c 3)" = "ELF" ] && ok "--obj writes an ELF object file" || bad "--obj writes an ELF object file" "no ELF magic"
    # linker problems are reported with exit code 1, and no stray files are left behind
    $BIN examples/prog1.citu --exe /nonexistent_dir/x >/dev/null 2>&1 && bad "bad --exe path fails" "exit code 0" || ok "bad --exe path fails"
    [ ! -e citu_out.s ] && ok "no stray citu_out.s" || bad "no stray citu_out.s" "file left in project root"
else
    echo "SKIP  Phase 6 native tests (gcc not found)"
fi

echo "-----"; echo "passed: $pass   failed: $fail"
[ "$fail" -eq 0 ]
