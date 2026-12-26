-- Every language feature that vlm promises. Runs with and without native code
local function check(name, value, expected)
    if value ~= expected then error(`{name}: expected {expected}, got {value}`, 2) end
end

check("argv", table.concat(argv, ","), "one,two words")
check("_VLM", type(_VLM), "string")

-- Globals belong to the script
counter = 1
function increment() counter += 1 end
increment()
check("globals", counter, 2)
check("library is read only", (pcall(function() string.foo = 1 end)), false)

const constant = 5
check("const", constant, 5)

if local found = string.match("key=value", "=(.*)") then
    check("if local", found, "value")
else
    error("if local: wrong branch")
end

local left, steps = 3, 0
local function take() left -= 1 return if left > 0 then left else nil end
while local item = take() do steps += item end
check("while local", steps, 3)

class Point
    public x: number
    public y: number
    function sum(self) return self.x + self.y end
end
check("class", Point({x = 1, y = 2}):sum(), 3)

@noinline
local function not_inlined(a: number) return a * 2 end
check("@noinline", not_inlined(4), 8)

@native
local function native(a: number, b: number) return a * b end
check("@native", native(6, 7), 42)

local list = {}
for i, v in {10, 20, 30} do
    if i == 2 then continue end
    table.insert(list, v)
end
check("continue and generalized iteration", table.concat(list, ","), "10,30")
check("interpolation", `{1 + 1} {"a"}`, "2 a")
check("integer division", 7 // 2, 3)
check("vector", (vector.create(1, 2, 3) + vector.one).z, 4)
check("bit32", bit32.bxor(5, 1), 4)

local data = buffer.create(8)
buffer.writef64(data, 0, 1.5)
check("buffer", buffer.readf64(data, 0), 1.5)

local thread = coroutine.create(function(a) return a + coroutine.yield(a) end)
coroutine.resume(thread, 1)
check("coroutine", select(2, coroutine.resume(thread, 2)), 3)

local ok, message = pcall(function() error({code = 7}) end)
check("error value", not ok and message.code, 7)

print("language: ok")
