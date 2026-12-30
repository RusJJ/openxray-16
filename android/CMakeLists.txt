cmake_minimum_required(VERSION 3.22)
project(OpenXRayAndroid LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF)
add_subdirectory(build/SDL2-2.32.10 SDL2)

get_filename_component(XRAY_SOURCE_DIR ".." ABSOLUTE)
include(../cmake/utils.cmake)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ALSOFT_UTILS OFF CACHE BOOL "")
set(ALSOFT_EXAMPLES OFF CACHE BOOL "")
set(ALSOFT_INSTALL OFF CACHE BOOL "")
set(ALSOFT_UPDATE_BUILD_VERSION OFF CACHE BOOL "")
set(LIBTYPE STATIC)
add_subdirectory(build/openal-soft-1.23.1 OpenAL)
set(BUILD_TESTING OFF CACHE BOOL "")
add_subdirectory(build/libogg-1.3.5 ogg)
add_library(Ogg::Ogg ALIAS ogg)

set(vorbis_dir build/libvorbis-1.3.7)
file(GLOB vorbis_sources ${vorbis_dir}/lib/*.c)
list(FILTER vorbis_sources EXCLUDE REGEX "/(barkmel|psytune|tone|vorbisenc|vorbisfile)[.]c$")
add_library(vorbis STATIC ${vorbis_sources})
target_include_directories(vorbis PUBLIC ${vorbis_dir}/include PRIVATE ${vorbis_dir}/lib)
target_link_libraries(vorbis PUBLIC ogg)
add_library(vorbisfile STATIC ${vorbis_dir}/lib/vorbisfile.c)
target_link_libraries(vorbisfile PUBLIC vorbis)
add_library(Vorbis::Vorbis ALIAS vorbis)
add_library(Vorbis::VorbisFile ALIAS vorbisfile)

add_library(theora STATIC)
foreach(source apiwrapper bitpack decapiwrapper decinfo decode dequant fragment huffdec idct info internal quant state)
    target_sources(theora PRIVATE build/libtheora-1.1.1/lib/${source}.c)
endforeach()
target_include_directories(theora PUBLIC build/libtheora-1.1.1/include)
target_link_libraries(theora PUBLIC ogg)
add_library(Theora::Theora ALIAS theora)

set(LUA_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build/lua-5.1.5/src")
file(GLOB lua_sources ${LUA_INCLUDE_DIR}/*.c)
list(FILTER lua_sources EXCLUDE REGEX "/(lua|luac|print)[.]c$")
# Lua stores string bytes after TString. Android's checked strchr sees only the header.
list(REMOVE_ITEM lua_sources "${LUA_INCLUDE_DIR}/lgc.c")
file(READ "${LUA_INCLUDE_DIR}/lgc.c" lua_gc)
string(REPLACE "weakkey = (strchr(svalue(mode), 'k') != NULL);
    weakvalue = (strchr(svalue(mode), 'v') != NULL);"
    "for (size_t j = 0; j < tsvalue(mode)->len && svalue(mode)[j]; ++j) {
      weakkey |= svalue(mode)[j] == 'k';
      weakvalue |= svalue(mode)[j] == 'v';
    }" lua_gc "${lua_gc}")
file(CONFIGURE OUTPUT lgc.c CONTENT "${lua_gc}" @ONLY)
list(APPEND lua_sources "${CMAKE_CURRENT_BINARY_DIR}/lgc.c")
# Shadow of Chernobyl scripts also use C and C++ comments.
list(REMOVE_ITEM lua_sources "${LUA_INCLUDE_DIR}/llex.c")
file(READ "${LUA_INCLUDE_DIR}/llex.c" lua_lexer)
string(REPLACE "case '-': {" [=[
case '/': {
        next(ls);
        if (ls->current == '/') {
          while (!currIsNewline(ls) && ls->current != EOZ) next(ls);
          continue;
        }
        if (ls->current != '*') return '/';
        next(ls);
        for (;;) {
          if (ls->current == EOZ) luaX_lexerror(ls, "unfinished comment", TK_EOS);
          if (currIsNewline(ls)) inclinenumber(ls);
          else if (ls->current == '*') {
            next(ls);
            if (ls->current == '/') { next(ls); break; }
          }
          else next(ls);
        }
        continue;
      }
      case '-': {]=] lua_lexer "${lua_lexer}")
file(CONFIGURE OUTPUT llex.c CONTENT "${lua_lexer}" @ONLY)
list(APPEND lua_sources "${CMAKE_CURRENT_BINARY_DIR}/llex.c")
add_library(Lua51 STATIC ${lua_sources})
target_include_directories(Lua51 PUBLIC ${LUA_INCLUDE_DIR} build/lua-5.1.5/etc)
set(LUA_LIBRARY Lua51)
set(XRAY_USE_LUAJIT OFF)

add_compile_definitions(XRAY_STATIC_BUILD XRAY_EXCEPTIONS=1)
include_directories(
    ../src ../src/Include ../src/Common ../Externals
    ../Externals/tracy/public ../Externals/imgui ${LUA_INCLUDE_DIR}
    ../Externals/luabind ../Externals/sse2neon
)
file(GLOB LZO_SOURCES build/lzo-2.10/src/*.c)
add_library(lzo STATIC ${LZO_SOURCES})
target_include_directories(lzo BEFORE PUBLIC build/lzo-2.10/include PRIVATE build/lzo-2.10)
add_library(LZO::LZO ALIAS lzo)
add_subdirectory(../src/utils/xrMiscMath xrMiscMath)
set_target_properties(xrMiscMath PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_subdirectory(../src/xrCore xrCore)
add_subdirectory(../src/Layers/xrRenderPC_GL xrRender_GL)
add_subdirectory(../Externals/OPCODE OPCODE)
add_subdirectory(../Externals/luabind luabind)
add_subdirectory(../Externals/xrLuaFix xrLuaFix)
add_subdirectory(../Externals/imgui-proj imgui)
set_target_properties(xrImGui xrLuaFix PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(xrImGui PRIVATE IMGUI_IMPL_OPENGL_ES3)
add_subdirectory(../src/Layers/xrAPI xrAPI)
foreach(module xrCDB xrMaterialSystem xrNetServer xrParticles xrScriptEngine xrSound xrEngine)
    add_subdirectory(../src/${module} ${module})
endforeach()

add_subdirectory(../Externals/ode ode)
add_subdirectory(../Externals/GameSpy GameSpy)
set_target_properties(GameSpy-oxr PROPERTIES POSITION_INDEPENDENT_CODE ON)
foreach(module xrAICore xrUICore xrPhysics xrGameSpy xrGame)
    add_subdirectory(../src/${module} ${module})
endforeach()
target_compile_options(xrGame PRIVATE -g0)
target_sources(xrUICore PRIVATE touch.cpp)
target_compile_options(xrAICore PRIVATE -fdelayed-template-parsing)
add_library(main SHARED main.cpp)
target_link_libraries(main PRIVATE xrGame xrRender_GL xrEngine xrCore xrAPI SDL2::SDL2 GLESv3 android log)
target_compile_definitions(xrScriptEngine PRIVATE LUA_OK=0)
target_link_options(main PRIVATE -Wl,-z,max-page-size=16384)
target_link_options(SDL2 PRIVATE -Wl,-z,max-page-size=16384)
