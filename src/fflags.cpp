#include "Luau/Common.h"
#include <Luau/CodeGen.h>

LUAU_FASTFLAG(DebugLuauIfLocalSyntax);
LUAU_FASTFLAG(DebugLuauUserDefinedClasses);
LUAU_FASTFLAG(DebugLuauUserDefinedClassesRuntime);

extern "C" void setup_fflags() {
    FFlag::DebugLuauIfLocalSyntax.value = true;
    FFlag::DebugLuauUserDefinedClasses.value = true;
    FFlag::DebugLuauUserDefinedClassesRuntime.value = true;
}

extern "C" void setup_codegen(lua_State *L) {
    if (Luau::CodeGen::isSupported()) {
        Luau::CodeGen::CompilationOptions native_opts{};

        // Set the "OnlyNativeModules" flag for native compilation:
        native_opts.flags = Luau::CodeGen::CodeGenFlags::CodeGen_OnlyNativeModules;

        Luau::CodeGen::CompilationResult res = Luau::CodeGen::compile(L, -1, native_opts);
    }
}
