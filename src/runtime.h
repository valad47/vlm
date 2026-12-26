#pragma once

#include "lua.h"
#define VLM_DIR ".vlm"

char *compile_source(const char *str, size_t size, size_t *bytecode_size);
lua_State *loadstring(lua_State* L, const char *str, size_t size, const char *chunkname);
