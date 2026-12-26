#!/bin/sh
# usage: sh tests/modules.sh <build directory> [luau source directory]
set -e
tests=$(cd "$(dirname "$0")" && pwd)
vlm=$(realpath "$1/vlm")
headers=$(realpath "${2:-$1/_deps/luau-src}")
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
export VLM_MODULE_DIR="$dir/modules"
mkdir "$VLM_MODULE_DIR" "$dir/pkg"

# Build against headers of this vlm, not of the installed one
printf '#!/bin/sh\nexec cc -I"%s/VM/include" "$@"\n' "$headers" > "$dir/cc"
chmod +x "$dir/cc"
export C_COMPILER="$dir/cc"

cd "$dir/pkg"
cat > build.luau <<'EOF'
return { pkgname = "pkg", pkgver = 1, luau_files = { "pkg.luau", "pkg_util.luau" }, c_files = { "pkg.c" } }
EOF
cat > pkg.luau <<'EOF'
local pkg = { count = 0, LOAD_SO = true, SO_PREFIX = "vlm_" }
function pkg.types() end
function pkg.object() end
function pkg.closed() end
function pkg.fail() end
function pkg.no_c_function() end
function pkg.util() return require("pkg_util")() end
return pkg
EOF
echo 'return function() return "from util" end' > pkg_util.luau
cat > pkg.c <<'EOF'
#include "lua.h"
#include "lualib.h"

static int closed = 0;
static void destructor(lua_State *L, void *data) { closed += *(int *)data; }

// Type numbers change between versions of Luau
int vlm_types(lua_State *L) {
    lua_pushboolean(L, lua_isnumber(L, 1) && lua_isstring(L, 2) && lua_istable(L, 3) && lua_isfunction(L, 4) && lua_isnil(L, 5) && lua_isbuffer(L, 6));
    return 1;
}
int vlm_object(lua_State *L) {
    *(int *)lua_newuserdatadtor(L, sizeof(int), destructor) = 1;
    return 1;
}
int vlm_closed(lua_State *L) { lua_pushinteger(L, closed); return 1; }
int vlm_fail(lua_State *L) { luaL_error(L, "from C: %s", luaL_checkstring(L, 1)); }
EOF
"$vlm" build
"$vlm" install pkg-1.vlp
"$vlm" install pkg-1.vlp # over the existing one

cd "$dir"
cat > main.luau <<'EOF'
local pkg = require_shared("pkg")
assert(pkg.types(1, "a", {}, print, nil, buffer.create(1)), "wrong types in C")
assert(pkg.util() == "from util")
assert(pkg.no_c_function() == nil)

for i = 1, 100 do pkg.object() end
for i = 1, 200000 do local garbage = {i} end
assert(pkg.closed() > 0, "destructor is not called")

local ok, message = pcall(pkg.fail, "text")
assert(not ok and string.find(message, "from C: text"), message)

pkg.count = 5
assert(require_shared("pkg").count == 5, "require_shared must return the same module")
assert(require("pkg").count == 0, "require must return a new module")
assert(require("local_module").name == "local")
print("modules: ok")
EOF
echo 'return { name = "local" }' > local_module.luau
"$vlm" run main.luau
VLM_NO_JIT=1 "$vlm" run main.luau

# Failed build must not leave a package
cd pkg; rm pkg-1.vlp
echo 'local x = = 1' > pkg_util.luau
if "$vlm" build > /dev/null 2>&1 || [ -f pkg-1.vlp ]; then echo "FAIL: broken package was built"; exit 1; fi
