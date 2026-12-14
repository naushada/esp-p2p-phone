# Lua 5.4 from the upstream tarball (fetched into src/ by the Dockerfile or scripts/fetch-lua.sh;
# not checked in). Only the library: no lua.c / luac.c interpreters.
file(GLOB LUA_SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/*.c)
list(FILTER LUA_SOURCES EXCLUDE REGEX "/(lua|luac)\\.c$")
idf_component_register(SRCS ${LUA_SOURCES} INCLUDE_DIRS src include)
# luaconf.h is patched to LUA_32BITS 1 when the sources are fetched (see Dockerfile.idf / fetch-lua.sh).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-all -Wno-error)
