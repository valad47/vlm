#!/bin/sh
# usage: sh tests/jit.sh <build directory> [luau source directory]
set -e
tests=$(cd "$(dirname "$0")" && pwd)
vlm=$(realpath "$1/vlm")
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
export VLM_MODULE_DIR="$dir/modules"
mkdir -p "$VLM_MODULE_DIR/installed"
cd "$dir"

# speedup <script> <minimum>: how many times native code is faster than the interpreter
speedup() {
    # Best of several runs, one after another, because frequency of CPU changes
    for run in 1 2 3 4 5; do
        "$vlm" run "$1" >> "$1.native"
        VLM_NO_JIT=1 "$vlm" run "$1" >> "$1.interpreter"
    done
    fast=$(sort -n "$1.native" | head -n 1); slow=$(sort -n "$1.interpreter" | head -n 1)
    echo "$1: interpreter $slow ms, native $fast ms"
    awk "BEGIN { exit !($slow >= $fast * $2) }" || { echo "FAIL: expected at least $2 times faster"; exit 1; }
}

# Prints time of the best run()
cat > timer <<'EOF'
local best = math.huge
for i = 1, 7 do
    local start = os.clock()
    run()
    best = math.min(best, os.clock() - start)
end
print(string.format("%.2f", best * 1000))
EOF

cat - timer > codegen.luau <<'EOF'
local function run()
    local sum = 0
    for i = 1, 3000000 do sum = bit32.bxor(sum, i) + (i % 7) * 0.5 end
end
EOF
speedup codegen.luau 1.5

# Installed module has no --!native, so it must be compiled when it becomes hot.
# Luau looks for hot functions during garbage collection, that is why the loop creates tables
cat > "$VLM_MODULE_DIR/installed/installed.luau" <<'EOF'
local function calculate(x: number)
    local sum = x
    for i = 1, 100 do sum = bit32.bxor(sum, i) + (i % 7) * 0.5 end
    return sum
end
return calculate
EOF
cat - timer > hot.luau <<'EOF'
local calculate = require("installed")
local function run() for i = 1, 40000 do local garbage = {calculate(i)} end end
EOF
speedup hot.luau 1.3

# Inlined function disappears from the traceback. Its effect on speed is too small to measure here.
# Must be an installed module: Luau counts calls only in the interpreter
mkdir "$VLM_MODULE_DIR/inlined"
cat > "$VLM_MODULE_DIR/inlined/inlined.luau" <<'EOF'
local function small(a) return a.value + 1 end
return { small = small, run = function(m, a) local result = m.small(a) return result end }
EOF
cat > inliner.luau <<'EOF'
local m = require("inlined")
local function trace() return select(2, xpcall(m.run, debug.traceback, m, nil)) end
assert(string.find(trace(), "function small"), "function is inlined too early")
for i = 1, 1000 do assert(m.run(m, {value = i}) == i + 1) end
print(if string.find(trace(), "function small") then "called" else "inlined")
EOF
[ "$("$vlm" run inliner.luau)" = inlined ] || { echo "FAIL: inliner does not work"; exit 1; }
[ "$(VLM_NO_JIT=1 "$vlm" run inliner.luau)" = called ] || { echo "FAIL: VLM_NO_JIT does not work"; exit 1; }
echo "jit: ok"
