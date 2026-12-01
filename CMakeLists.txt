cmake_minimum_required(VERSION 3.20)
project(paperboy_recomp C CXX)
set(CMAKE_CXX_STANDARD 14)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)

# SDL2 (window, audio, input): official repo. Linked statically on Windows; on Android it is
# the shared libSDL2.so that SDL's Java activity loads.
# (Android builds reuse the PC build's downloads: android/app/build.gradle.kts passes
#  FETCHCONTENT_SOURCE_DIR_* pointing at build/_deps.)
if(ANDROID)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
else()
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()
set(SDL_TEST OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL2
    URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.32.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(SDL2)

# Musashi 68000 interpreter (MIT licence), pinned to one commit. Download only.
FetchContent_Declare(musashi
    GIT_REPOSITORY https://github.com/kstenerud/Musashi.git
    GIT_TAG 313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd)
FetchContent_GetProperties(musashi)
if(NOT musashi_POPULATED)
    FetchContent_Populate(musashi)
endif()

# Musashi's sources are used unchanged; our settings (68000 only, interrupt-acknowledge
# callback) are force-included before its m68kconf.h, whose options are all #ifndef.
set(MUSASHI_SRC ${musashi_SOURCE_DIR})
set(MUSASHI_GLUE ${CMAKE_SOURCE_DIR}/runtime/src/musashi_glue.h)

if(ANDROID)
    # m68kmake is a build-time tool and cannot run when cross-compiling for a phone: use the
    # opcode tables the PC build generated (they depend only on Musashi, not on the ROM).
    set(MUSASHI_GEN ${CMAKE_SOURCE_DIR}/build/musashi_gen)
    if(NOT EXISTS ${MUSASHI_GEN}/m68kops.c)
        message(FATAL_ERROR "Build the PC version first (cmake --build build): it generates ${MUSASHI_GEN}")
    endif()
else()
    set(MUSASHI_GEN ${CMAKE_BINARY_DIR}/musashi_gen)
    file(MAKE_DIRECTORY ${MUSASHI_GEN})
    add_executable(m68kmake ${MUSASHI_SRC}/m68kmake.c)
    target_compile_options(m68kmake PRIVATE -w -include ${MUSASHI_GLUE})
    add_custom_command(
        OUTPUT ${MUSASHI_GEN}/m68kops.c ${MUSASHI_GEN}/m68kops.h
        COMMAND m68kmake ${MUSASHI_GEN} ${MUSASHI_SRC}/m68k_in.c
        DEPENDS m68kmake ${MUSASHI_SRC}/m68k_in.c
        COMMENT "Generating Musashi opcode tables")
endif()

add_library(musashi STATIC
    ${MUSASHI_SRC}/m68kcpu.c
    ${MUSASHI_SRC}/m68kdasm.c
    ${MUSASHI_SRC}/softfloat/softfloat.c
    ${MUSASHI_GEN}/m68kops.c
    runtime/src/musashi_extra.c)
target_include_directories(musashi PUBLIC ${MUSASHI_SRC} ${MUSASHI_GEN} ${CMAKE_SOURCE_DIR}/runtime/src)
target_compile_options(musashi PRIVATE -w -O2 -include ${MUSASHI_GLUE})

# Sound: Z80 core (superzazu/z80, MIT) and YM2612 core (ymfm, BSD-3), pinned commits.
# Download only; we compile the files ourselves.
FetchContent_Declare(z80core
    GIT_REPOSITORY https://github.com/superzazu/z80.git
    GIT_TAG d64fe10a2274e5e40019b1086bf7d8990cbc5f23)
FetchContent_Declare(ymfm
    GIT_REPOSITORY https://github.com/aaronsgiles/ymfm.git
    GIT_TAG 81aec25ccbb98f4873a255f7551ac4dadac59b4a)
FetchContent_GetProperties(z80core)
if(NOT z80core_POPULATED)
    FetchContent_Populate(z80core)
endif()
FetchContent_GetProperties(ymfm)
if(NOT ymfm_POPULATED)
    FetchContent_Populate(ymfm)
endif()
add_library(z80core STATIC ${z80core_SOURCE_DIR}/z80.c)
target_include_directories(z80core PUBLIC ${z80core_SOURCE_DIR})
target_compile_options(z80core PRIVATE -w -O2)
add_library(ymglue STATIC
    runtime/src/ym_glue.cpp
    ${ymfm_SOURCE_DIR}/src/ymfm_opn.cpp
    ${ymfm_SOURCE_DIR}/src/ymfm_adpcm.cpp
    ${ymfm_SOURCE_DIR}/src/ymfm_ssg.cpp
    ${ymfm_SOURCE_DIR}/src/ymfm_misc.cpp)
target_include_directories(ymglue PRIVATE ${ymfm_SOURCE_DIR}/src)
target_compile_options(ymglue PRIVATE -w -O2)

# Translated game code from tools/recomp.py (local only, never shared), or an empty stub.
# Compiled with Musashi's internal header and settings: it works on Musashi's registers.
# PB_NO_GAME_CODE=ON always uses the stub: a build with none of the game in it, which runs the
# player's own ROM on the 68000 interpreter (the "bring your own ROM" Android app).
option(PB_NO_GAME_CODE "Build without the translated game code (interpreter only)" OFF)
if(NOT PB_NO_GAME_CODE AND EXISTS ${CMAKE_SOURCE_DIR}/generated/native_table.c)
    file(GLOB NATIVE_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/generated/*.c)
else()
    set(NATIVE_SOURCES runtime/src/native_stub.c)
endif()
add_library(native_code STATIC ${NATIVE_SOURCES})
target_include_directories(native_code PRIVATE runtime/src ${MUSASHI_SRC} ${MUSASHI_GEN})
target_compile_options(native_code PRIVATE -w -O1 -include ${MUSASHI_GLUE})
add_dependencies(native_code musashi)

# The native runtime: paperboy.exe on Windows; on Android libmain.so, which SDL's Java activity
# loads and starts (SDL renames main() to SDL_main there).
set(RUNTIME_SOURCES
    runtime/src/main.c
    runtime/src/bus.c
    runtime/src/vdp.c
    runtime/src/runlog.c
    runtime/src/sound.c
    runtime/src/native.c
    runtime/src/state.c
    runtime/src/settings.c
    runtime/src/osd.c
    runtime/src/display.c
    runtime/src/input.c
    runtime/src/widescreen.c
    runtime/src/touch.c
    runtime/src/platform.c
    runtime/src/romdialog.c
    runtime/src/png.c)
if(ANDROID)
    add_library(main SHARED ${RUNTIME_SOURCES})
    set(GAME main)
    target_link_libraries(main PRIVATE native_code musashi z80core ymglue SDL2::SDL2 log)
else()
    add_executable(paperboy ${RUNTIME_SOURCES})
    set(GAME paperboy)
    target_link_libraries(paperboy PRIVATE native_code musashi z80core ymglue SDL2::SDL2main SDL2::SDL2-static comdlg32)
endif()
target_include_directories(${GAME} PRIVATE runtime/src)
target_compile_options(${GAME} PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)
set_target_properties(${GAME} PROPERTIES LINKER_LANGUAGE CXX)   # ymfm is C++
if(MINGW)
    target_link_options(paperboy PRIVATE -static)
endif()

# Instruction-length checker: compares tools/m68k.py against Musashi's disassembler
if(NOT ANDROID)
    add_executable(dasmcheck runtime/tools/dasmcheck.c)
    target_link_libraries(dasmcheck PRIVATE musashi)
endif()
