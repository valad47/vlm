cmake_minimum_required(VERSION 3.30)

project(vlm)
set(VLM_VERSION "0.9")

include(FetchContent)

option(LUAU_BUILD_CLI "Build CLI" OFF)
option(LUAU_BUILD_TESTS "Build tests" OFF)
option(LUAU_EXTERN_C "Use extern C for all APIs" ON)

set(LUAU_VERSION 0.738)
FetchContent_Declare(
    Luau
    URL https://github.com/luau-lang/luau/archive/refs/tags/${LUAU_VERSION}.tar.gz
)

FetchContent_Declare(
    json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
)

FetchContent_MakeAvailable(Luau json)

add_library(vlmruntime SHARED src/runtime.c)
target_compile_options(Luau.Compiler PUBLIC -fPIC)
target_compile_options(Luau.CodeGen PUBLIC -fPIC)
target_compile_options(Luau.Bytecode PUBLIC -fPIC)
target_compile_options(Luau.VM PUBLIC -fPIC)
target_compile_options(Luau.Ast PUBLIC -fPIC)

target_compile_options(vlmruntime PUBLIC
    -ULUA_API
    -ULUACODE_API
    -ULUACODEGEN_API
    -ULUAJITINLINER_API
    
    -DLUA_API=
    -DLUACODE_API=
    -DLUACODEGEN_API=
    -DLUAJITINLINER_API=
)

target_link_libraries(vlmruntime PRIVATE
    Luau.VM
    Luau.Common
    Luau.Compiler
    Luau.Ast
    Luau.Bytecode
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,Luau.Inliner>"
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,Luau.CodeGen>"
)

add_executable(vlm
    src/main.c
    src/stdlib.c
    src/package.c
    src/fflags.cpp
    src/headers.cpp
)  
target_include_directories(vlm PRIVATE
    ${luau_SOURCE_DIR}/VM/include
    ${luau_SOURCE_DIR}/Ast/include
    ${luau_SOURCE_DIR}/Compiler/include
    ${luau_SOURCE_DIR}/CodeGen/include
    ${luau_SOURCE_DIR}/Common/include
    ${luau_SOURCE_DIR}/Inliner/include
)
set_property(TARGET vlm PROPERTY C_STANDARD 23)
target_link_libraries(vlm PRIVATE vlmruntime)
target_compile_definitions(vlm PUBLIC VLM_VERSION="${VLM_VERSION}")

add_executable(vlm-analyzer src/analyzer.cpp src/analysis.cpp src/lsp.cpp src/headers.cpp)
set_property(TARGET vlm-analyzer PROPERTY CXX_STANDARD 17)
target_link_libraries(vlm-analyzer PRIVATE Luau.Analysis nlohmann_json::nlohmann_json)

install(TARGETS vlm vlm-analyzer DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(TARGETS vlmruntime DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES vlm-remotes.luau DESTINATION "/etc")
# Absolute path, because vlm build passes -I/usr/include/vlm
install(FILES
    ${luau_SOURCE_DIR}/VM/include/lua.h
    ${luau_SOURCE_DIR}/VM/include/luaconf.h
    ${luau_SOURCE_DIR}/VM/include/lualib.h
    ${luau_SOURCE_DIR}/Compiler/include/luacode.h
    DESTINATION "/usr/include/vlm")
