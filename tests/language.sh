#!/bin/sh
# usage: sh tests/language.sh <build directory> [luau source directory]
set -e
tests=$(cd "$(dirname "$0")" && pwd)
vlm=$(realpath "$1/vlm")
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
export VLM_MODULE_DIR="$dir/modules"
mkdir "$VLM_MODULE_DIR"
cd "$dir"

"$vlm" run "$tests/language.luau" one "two words"
VLM_NO_JIT=1 "$vlm" run "$tests/language.luau" one "two words"

# fails <script> <expected text>: script must exit with 1 and explain why
fails() {
    printf '%s\n' "$1" > script.luau
    if "$vlm" run script.luau > out 2>&1; then echo "FAIL: no error from: $1"; exit 1; fi
    grep -qF "$2" out || { echo "FAIL: no [$2] from: $1"; cat out; exit 1; }
}
echo 'error("inner")' > broken.luau
fails 'error("boom")' 'script.luau"]:1: boom'
fails 'error(setmetatable({}, {__tostring = function() return "custom" end}))' 'custom'
fails 'local x = = 1' 'Expected identifier'
fails 'coroutine.yield()' 'attempt to yield from main script'
fails 'require("nowhere")' 'Module not found: [nowhere]'
fails 'require("broken")' 'broken.luau"]:1: inner'
echo "errors: ok"
