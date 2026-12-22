cmake_minimum_required(VERSION 3.22)
project(TMNFPlanet VERSION 0.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "TMNFPlanet must be built as 32-bit (x86/Win32) to match TmForever.exe. Use vcvars32.bat or -A Win32.")
endif()

# Static CRT (/MT) so the proxy DLL has zero external VCRUNTIME dependencies inside the game folder
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(FetchContent)

# ---------------------------------------------------------------------------
# 1. MinHook
# ---------------------------------------------------------------------------
FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG        v1.3.3
    GIT_SHALLOW    TRUE
)

# ---------------------------------------------------------------------------
# 2. Dear ImGui (v1.91.8)
# ---------------------------------------------------------------------------
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.8
    GIT_SHALLOW    TRUE
)

# ---------------------------------------------------------------------------
# 3. AngelScript (official GitHub mirror)
# ---------------------------------------------------------------------------
set(AS_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    angelscript
    GIT_REPOSITORY https://github.com/anjo76/angelscript.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  sdk/angelscript/projects/cmake
)

FetchContent_MakeAvailable(minhook imgui angelscript)

# MinHook static library (32-bit x86 HDE32)
add_library(minhook_lib STATIC
    "${minhook_SOURCE_DIR}/src/buffer.c"
    "${minhook_SOURCE_DIR}/src/hook.c"
    "${minhook_SOURCE_DIR}/src/trampoline.c"
    "${minhook_SOURCE_DIR}/src/hde/hde32.c"
)
target_include_directories(minhook_lib PUBLIC "${minhook_SOURCE_DIR}/include")

# AngelScript standard add-ons
set(AS_ADDON_DIR "${angelscript_SOURCE_DIR}/sdk/add_on")
add_library(angelscript_addons STATIC
    "${AS_ADDON_DIR}/scriptstdstring/scriptstdstring.cpp"
    "${AS_ADDON_DIR}/scriptstdstring/scriptstdstring_utils.cpp"
    "${AS_ADDON_DIR}/scriptarray/scriptarray.cpp"
    "${AS_ADDON_DIR}/scriptmath/scriptmath.cpp"
    "${AS_ADDON_DIR}/scriptdictionary/scriptdictionary.cpp"
    "${AS_ADDON_DIR}/scriptbuilder/scriptbuilder.cpp"
)
target_include_directories(angelscript_addons PUBLIC
    "${angelscript_SOURCE_DIR}/sdk/angelscript/include"
    "${AS_ADDON_DIR}"
)
target_link_libraries(angelscript_addons PUBLIC angelscript)

# Dear ImGui static library with Win32 + DX9 backends
add_library(imgui_dx9 STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_dx9.cpp"
)
target_include_directories(imgui_dx9 PUBLIC
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
)
target_link_libraries(imgui_dx9 PUBLIC d3d9)

# ---------------------------------------------------------------------------
# TMNFPlanet Proxy DLL (outputs dinput8.dll)
# ---------------------------------------------------------------------------
add_library(dinput8 SHARED
    src/proxy/dinput8.def
    src/proxy/dinput8_proxy.cpp
    src/core/logger.cpp
    src/core/paths.cpp
    src/core/runtime.cpp
    src/hooks/d3d9_hook.cpp
    src/game/memory.cpp
    src/game/tmnf_state.cpp
    src/net/replay_bridge.cpp
    src/ui/overlay.cpp
    src/scripting/script_engine.cpp
    src/scripting/bindings_core.cpp
    src/scripting/bindings_ui.cpp
    src/scripting/bindings_game.cpp
    src/scripting/bindings_net.cpp
    src/scripting/plugin_manager.cpp
)

target_include_directories(dinput8 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(dinput8 PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    TMNFPLANET_VERSION="${PROJECT_VERSION}"
)

if(MSVC)
    target_compile_options(dinput8 PRIVATE /W3 /MP /EHsc)
endif()

target_link_libraries(dinput8 PRIVATE
    minhook_lib
    imgui_dx9
    angelscript
    angelscript_addons
    d3d9
    user32
    shell32
    winhttp
    ws2_32
    bcrypt
)

set_target_properties(dinput8 PROPERTIES
    OUTPUT_NAME "dinput8"
    PREFIX ""
)
