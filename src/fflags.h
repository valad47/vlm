#pragma once

#include "lua.h"

#ifdef __cplusplus
extern "C" {
#endif

// Enables all finished Luau features. Must be called before anything else from Luau
void setup_fflags(void);

// Prepares native code generation and inliner. Must be called before loading any code
void setup_jit(lua_State *L);

// Compiles chunk on top of the stack to native code. Installed modules are compiled only if they
// have --!native, to start faster. Any other function is compiled later, when it becomes hot
void compile_native(lua_State *L, int installed);

#ifdef __cplusplus
}
#endif
