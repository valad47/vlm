#!/usr/bin/env python3
# usage: python3 tests/lsp.py <build directory>
import json, os, subprocess, sys, tempfile

root = os.path.realpath(tempfile.mkdtemp())
os.makedirs(f"{root}/modules/cmod/src")
os.makedirs(f"{root}/with space")
with open(f"{root}/modules/cmod/src/cmod.luau", "w") as f:
    f.write("local cmod = {}\ncmod.LOAD_SO = true\nfunction cmod.typed(name: string): string end\nreturn cmod\n")

server = subprocess.Popen([os.path.join(sys.argv[1], "vlm-analyzer"), "--lsp"], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, env={**os.environ, "VLM_MODULE_DIR": f"{root}/modules"})
path = f"{root}/with space/main.luau"
uri = "file://" + path.replace(" ", "%20")
counter = 0

def write(message):
    data = json.dumps({"jsonrpc": "2.0", **message}).encode()
    server.stdin.write(b"Content-Length: %d\r\n\r\n" % len(data) + data)
    server.stdin.flush()

def read():
    size = 0
    while (line := server.stdout.readline().strip()):
        size = int(line.split(b":")[1])
    return json.loads(server.stdout.read(size))

def request(method, params):
    global counter
    counter += 1
    write({"id": counter, "method": method, "params": params})
    answer = read()
    assert answer["id"] == counter, answer
    return answer

def at(line, character):
    return {"textDocument": {"uri": uri}, "position": {"line": line, "character": character}}

def change(text):
    write({"method": "textDocument/didChange", "params": {"textDocument": {"uri": uri}, "contentChanges": [{"text": text}]}})
    return read()["params"]["diagnostics"]

capabilities = request("initialize", {"capabilities": {"general": {"positionEncodings": ["utf-16", "utf-8"]}}})["result"]
assert capabilities["capabilities"]["positionEncoding"] == "utf-8"
write({"method": "initialized", "params": {}})

text = '--!strict\nlocal cmod = require_shared("cmod")\ncmod.nope()\nprint(cmod.typed("ку"))\n'
write({"method": "textDocument/didOpen", "params": {"textDocument": {"uri": uri, "text": text}}})
published = read()["params"]
assert published["uri"] == uri
assert [d["range"]["start"]["line"] for d in published["diagnostics"] if d["severity"] == 1] == [2], published

assert "string" in request("textDocument/hover", at(3, 13))["result"]["contents"]["value"]
target = request("textDocument/definition", at(3, 13))["result"]
assert target["uri"].endswith("cmod/src/cmod.luau") and target["range"]["start"]["line"] == 2, target
assert request("textDocument/definition", at(1, 30))["result"]["uri"].endswith("cmod.luau")
assert request("textDocument/definition", at(3, 7))["result"]["range"]["start"]["line"] == 1
assert request("textDocument/definition", at(3, 2))["result"] is None  # builtin print

# Unfinished code, unsaved
unfinished = change('--!strict\nlocal cmod = require_shared("cmod")\ncmod.\n')
assert unfinished and "%error-id%" not in str(unfinished), unfinished
assert change('local cmod = require_shared("cmod")\nlocal function f()\n    cmod.\nend\n')
labels = [item["label"] for item in request("textDocument/completion", at(2, 9))["result"]]
assert "typed" in labels, labels
assert change('print("ok")\n') == []

assert request("textDocument/unknown", {})["error"]["code"] == -32601
assert "error" in request("textDocument/hover", {})
write({"method": "textDocument/didSave", "params": {"textDocument": {"uri": uri}}})
assert read()["params"]["diagnostics"] == []
request("shutdown", {})
write({"method": "exit"})
assert server.wait(5) == 0
print("OK")
