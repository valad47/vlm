#include "runtime.h"
#include "lua.h"
#include "luacode.h"
#include "lualib.h"
#include <stdio.h>
#include <stdlib.h>

char *compile_source(const char *str, size_t size, size_t *bytecode_size) {
    return luau_compile(str, size, &(struct lua_CompileOptions){
        .optimizationLevel = 2,
        .debugLevel = 1,
        .typeInfoLevel = 1
    }, bytecode_size);
}

lua_State *loadstring(lua_State* L, const char *str, size_t size, const char *chunkname) {
    size_t bytecode_size;

    char *bytecode = compile_source(str, size, &bytecode_size);

    lua_State* ML = lua_newthread(L);
    luaL_sandboxthread(ML);
    int result = luau_load(ML, chunkname ? chunkname : "vlm", bytecode, bytecode_size, 0);

    if(result != LUA_OK) {
        fprintf(stderr, "Failed to load bytecode:\n%s\n", lua_tostring(ML, -1));
        exit(1);
    }

    free(bytecode);
    return ML;
}
