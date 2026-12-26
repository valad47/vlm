#!/bin/sh
# usage: sh tests/analyzer.sh <build directory> [luau source directory]
set -e
analyzer=$(realpath "$1/vlm-analyzer")
vlm=$(realpath "$1/vlm")
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
export VLM_MODULE_DIR="$dir/modules"
mkdir -p "$VLM_MODULE_DIR/cmod/src" "$VLM_MODULE_DIR/bytecode"
cd "$dir"

cat > "$VLM_MODULE_DIR/cmod/src/cmod.luau" <<'EOF'
local cmod = {}
cmod.LOAD_SO = true
function cmod.untyped() end
function cmod.typed(name: string): string end
return cmod
EOF
: > "$VLM_MODULE_DIR/bytecode/bytecode.vlb"
echo 'return { add = function(a: number, b: number): number return a + b end }' > helper.luau

cat > good.luau <<'EOF'
--!strict
local cmod = require_shared("cmod")
local bytecode = require_shared("bytecode")
local helper = require("helper")
print(cmod.untyped("a", 1), cmod.typed("a"), bytecode.anything(1), helper.add(1, 2), argv[1], _VLM)
if local text = cmod.typed("b") then print(text) end
local function next_item(): string? return nil end
while local item = next_item() do print(item) end
EOF
"$analyzer" good.luau 2>/dev/null || { echo "FAIL: good.luau was rejected"; exit 1; }

cat > bad.luau <<'EOF'
--!strict
local cmod = require_shared("cmod")
local number: number = cmod.typed("a")
cmod.missing()
print(number, require("helper").add(1, "2"), require_shared("nowhere"))
EOF
if "$analyzer" bad.luau > out; then echo "FAIL: bad.luau was accepted"; exit 1; fi
for expected in 'bad.luau(3,24): TypeError' "Key 'missing' not found" 'bad.luau(5,40): TypeError' 'Unknown require: nowhere'; do
    grep -qF "$expected" out || { echo "FAIL: no [$expected] in:"; cat out; exit 1; }
done

# vlm build packs only function headers
mkdir pkg && cd pkg
echo 'return { pkgname = "pkg", pkgver = 1, luau_files = { "pkg.luau" } }' > build.luau
cat > pkg.luau <<'EOF'
--!strict
local pkg = {} -- secret comment
function pkg.add(a: number, b): number
    local secret = function() return b end
    return a + secret()
end
function pkg.any(a) return a end
return pkg
EOF
cat > expected <<'EOF'
--!strict
local pkg = {}
function pkg.add(a: number, b: any): number error('') end
function pkg.any(a: any): ...any error('') end
return pkg
EOF
"$vlm" build > /dev/null
sed 's/ *$//' build/src/pkg.luau | diff expected - || { echo "FAIL: wrong headers"; exit 1; }
echo "OK"
