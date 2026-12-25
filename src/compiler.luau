local build_file
local _, err = pcall(function()
    build_file = require("build")
end)
if err then
   error(`Currend directory does not contains [build.luau], or error:\n{err}`)
end

local pkgname = build_file.pkgname
local compiler = build_file.compiler or getenv("C_COMPILER") or "cc"

mkdir("build")
mkdir("build/src")
if build_file.c_files then
   local executable = "build/"..pkgname.. ".so";
   if build_file.c_args then
       table.move(build_file.c_args, 1, #build_file.c_args, #build_file.c_files + 1, build_file.c_files)
   end
   execute(
       compiler,
       "-shared",
       "-o",
       executable,
       "-I/usr/include/vlm",
       "-ggdb",
       "-lvlmruntime",
       "-O2",
       "-fPIC",
       "-Wall",
       table.unpack(build_file.c_files)
   )
end
for i, v in build_file.luau_files do
    local out = string.split(v, "/")
    out = string.split(out[#out], ".lua")
    out = out[1]
    luaucompile(v, "build/"..
        out..
        ".vlb")
    --Function headers for vlm-analyzer, runtime loads .vlb
    luauheaders(v, `build/src/{out}.luau`)
end

local pkginfo =
    `return \{\n`..
    `    pkgname = "{pkgname}",\n`..
    `    pkgver = "{build_file.pkgver}",\n`..
    `    dependency = \{\n`

if build_file.dependency then
    for i,v in build_file.dependency do
       pkginfo = pkginfo..`        "{v}",\n`
    end
end

pkginfo =
    pkginfo..
    "    }\n"..
    "}"

fwrite("build/pkginfo.luau", pkginfo)

execute(
    "tar",
    "-czf",
    `{pkgname}-{build_file.pkgver}.vlp`,
    "build"
)

print(`Succesfully builded package [{pkgname}]`)
