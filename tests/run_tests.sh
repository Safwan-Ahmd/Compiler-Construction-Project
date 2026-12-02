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

# 7. Phase 4 Part 2 (--opt): (a) optimized IR equals the expected IR,
#    (b) running the optimized IR prints the same as the unoptimized IR
for f in tests/opt/*.citu; do
    n=$(basename "$f" .citu)
    $BIN "$f" --ir --opt 2>/dev/null | tail -n +2 >out/$n.optir
    if diff -q "tests/opt/$n.ir" "out/$n.optir" >/dev/null; then ok "opt/$n (ir)"; else bad "opt/$n (ir)" "optimized IR differs from tests/opt/$n.ir"; fi
    $BIN "$f" --run --opt >out/$n.optrun 2>/dev/null
    if diff -q "tests/opt/$n.out" "out/$n.optrun" >/dev/null; then ok "opt/$n (output)"; else bad "opt/$n (output)" "optimized program prints something different"; fi
done
# every program in tests/run must print the same with and without --opt
for f in tests/run/*.citu; do
    n=$(basename "$f" .citu)
    $BIN "$f" --run --opt >out/$n.optrun 2>/dev/null
    if diff -q "tests/run/$n.out" "out/$n.optrun" >/dev/null; then ok "run+opt/$n"; else bad "run+opt/$n" "output changed by --opt"; fi
done
# plain mode (Part 1) must NOT optimize: constants stay as instructions
$BIN tests/opt/const_fold.citu --ir | grep -q "t1 = 3 \* 4" && ok "part1 stays unoptimized" || bad "part1 stays unoptimized" "default mode must not fold"

echo "-----"; echo "passed: $pass   failed: $fail"
[ "$fail" -eq 0 ]
