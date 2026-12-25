#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lua.h"
#include "lualib.h"
#include "luacodegen.h"
#include "luajitinliner.h"

#include "vlmstdlib.h"
#include "package.h"
#include "runtime.h"
#include "fflags.h"

void vlm_run(int argc, char **argv) {
    if(argc < 3) {
        fprintf(stderr, "No file provided");
        exit(1);
    }

    FILE *fd = fopen(argv[2], "r");
    if(!fd){
        fprintf(stderr, "Cannot open file [%s]\n", argv[2]);
        exit(1);
    }
    fseek(fd, 0, SEEK_END);
    int fsize = ftell(fd);
    fseek(fd, 0, SEEK_SET);

    char *buffer = malloc(fsize+16);
    memset(buffer, 0, fsize+16);
    fread(buffer, fsize+16, 1, fd);

    setup_fflags();

    lua_State* L = luaL_newstate();

    luaL_openlibs(L);
    vlm_stdinit(L);

    lua_createtable(L, 0, argc - 3);
    for(int i = 3; i <= argc; i++) {
        lua_pushstring(L, argv[i]);
        lua_rawseti(L, -2, i - 2);
    }
    lua_setglobal(L, "argv");

    luaL_sandbox(L);

    lua_State *ML = loadstring(L, buffer, strlen(buffer), argv[2]);

    luau_enable_jit_inliner(ML);
    setup_codegen(ML);

    free(buffer);

    int status = lua_resume(ML, L, 0);
    if(status == LUA_YIELD) {
        fprintf(stderr, "Runtime error: attempt to yield from main script\n");
        exit(1);
    }
    if(status != LUA_OK) {
        fprintf(stderr, "Runtime error: %s\n", luaL_tolstring(ML, -1, NULL));
        fprintf(stderr, "Stack size: %d\n", lua_gettop(L));
        fprintf(stderr, "Value on top of stack: %s", lua_typename(L, 2));
        exit(1);
    }
    lua_close(L);
}

const char help_message[] =
    "Usage: %s <command> <file>\n"
    "\n"
    "Commands:\n"
    "\trun\t- run script\n"
    "\thelp\t- show this message\n"
    "\tbuild\t- build a .vlp package\n"
    "\tinstall\t- install a .vlp package\n"
;

int main(int argc, char **argv) {
    if(argc <= 1) {
        printf(help_message, argv[0]);
        exit(0);
    }

    if(!strcmp("help", argv[1])) {
        printf(help_message, argv[0]);
        return 0;
    }
    else if(!strcmp("run", argv[1])) {
        vlm_run(argc, argv);
        return 0;
    }
    else if(!strcmp("build", argv[1])) {
        builder(argc, argv);
        return 0;
    }
    else if(!strcmp("install", argv[1])) {
        installer(argc, argv);
        return 0;
    }

    printf("Invalid command [%s]\n", argv[1]);
    return 1;
}
