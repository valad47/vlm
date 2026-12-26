#include "fflags.h"

#include "Luau/CodeGen.h"
#include "Luau/Common.h"
#include "Luau/ExperimentalFlags.h"
#include "Luau/JitInliner.h"

#include <cstdlib>
#include <cstring>

LUAU_FASTFLAG(DebugLuauUserDefinedClasses);
LUAU_FASTFLAG(DebugLuauUserDefinedClassesRuntime);

void setup_fflags(void) {
    // Same as in official luau executable: new features are ready, but off by default for embedders
    for(Luau::FValue<bool> *flag = Luau::FValue<bool>::list; flag; flag = flag->next)
        if(!strncmp(flag->name, "Luau", 4) && !Luau::isAnalysisFlagExperimental(flag->name))
            flag->value = true;

    FFlag::DebugLuauUserDefinedClasses.value = true;
    FFlag::DebugLuauUserDefinedClassesRuntime.value = true;
}

static Luau::CodeGen::CompilationOptions native_options() {
    Luau::CodeGen::CompilationOptions options;
    options.runtimeFeedback = true;
    return options;
}

// VLM_NO_JIT helps to find out if a bug is in the native code
static bool jit_enabled() {
    static bool enabled = !getenv("VLM_NO_JIT") && Luau::CodeGen::isSupported();
    return enabled;
}

void setup_jit(lua_State *L) {
    if(!jit_enabled()) return;
    Luau::CodeGen::create(L);
    Luau::JitInliner::setup(L);
    Luau::CodeGen::enableRuntimeCompilation(L, native_options(), true);
}

void compile_native(lua_State *L, int installed) {
    if(!jit_enabled()) return;
    Luau::CodeGen::CompilationOptions options = native_options();
    if(installed) options.flags = Luau::CodeGen::CodeGen_OnlyNativeModules;
    Luau::CodeGen::compile(L, -1, options); // on failure function stays in the interpreter
}
