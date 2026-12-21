cmake_minimum_required(VERSION 3.20)
# CMake's dependency wrapper around rc.exe fails here with RC1107; the icon has no includes to track.
set(CMAKE_NINJA_CMCLDEPS_RC OFF)
project(GNomeNative C CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Use MSVC x86 for the native32 ABI bridge")
endif()
set(PC "${CMAKE_CURRENT_SOURCE_DIR}/.tools/pcrecomp")
file(GLOB_RECURSE LIFTED CONFIGURE_DEPENDS "generated/*.c")
list(FILTER LIFTED EXCLUDE REGEX "/bootstrap/")
add_executable(GNomeNative native/main.c native/graphics.c native/rw_gpu.c native/rw_gpu_live.c native/profile.c native/window.c native/probe_input.c native/gamepad.c native/mouselook.c native/viewdist.c native/online.c native/gamelist.c native/playtest.c native/profiler.c native/env.c native/texmod.c native/filetrace.c native/timertrace.c native/killfeed.c native/pilothud.c native/collide.c native/smartai.c native/fraglimit.c native/modes.c native/coop.c native/upnp.c native/crash.c native/audio.cpp native/moviemod.cpp native/widescreen.c native/freecam.c native/replay.c native/modelmod.c native/modelimport.c native/artmod.c native/mapmod.c native/scriptmod.c ${LIFTED}
  native/runtime.c
  ${PC}/runtime/native32/modules32.c
  "${CMAKE_CURRENT_SOURCE_DIR}/build/dplay32.c"
  ${PC}/runtime/native32/net32.c
  ${PC}/runtime/native32/regbox32.c
  ${PC}/runtime/recomp32/image_loader.c
  ${PC}/runtime/recomp32/recomp_trace.c)
set_property(TARGET GNomeNative PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_include_directories(GNomeNative PRIVATE generated ${PC}/runtime/recomp32 ${PC}/runtime/native32 ${PC}/runtime/win32hle)
# RECOMP_RESOLVE_CACHE: pcrecomp's opt-in cache of indirect-call targets, for
# hosts where one thread at a time runs lifted code (native32's machine lock).
# Measured 2026-12-12: recomp_lookup was 9% of gameplay samples without it.
target_compile_definitions(GNomeNative PRIVATE _CRT_SECURE_NO_WARNINGS RECOMP_TRACE RECOMP_RESOLVE_CACHE=16384)
target_compile_options(GNomeNative PRIVATE /W0 /bigobj "/FI${CMAKE_CURRENT_SOURCE_DIR}/generated/all_funcs.h")
# pcrecomp's layout (cmake/pcrecomp_gen.cmake): only the lifted C is unoptimised
# (huge files, register-global code, little gain); the runtime, presenter and
# host keep the Release /O2. Until 2026-12-12 the whole target was /Od.
# The lifted C is optimised (/O2) by default since 2026-12-12: game-thread CPU
# 10.9-13.1 -> 8.8-9.1 ms a frame (alternating A/B runs), both frame gates pass,
# the save it writes is byte-identical to the /Od build's, loaded-mission shots
# differ by no more than /Od differs from itself, packaged hardware combat clean.
# Full build ~1.5 min. -DGNOME_GEN_OPT=OFF restores /Od on the lifted C (fast
# compile, e.g. while iterating on the lifter).
option(GNOME_GEN_OPT "optimise the generated C (slow to compile)" ON)
if(NOT GNOME_GEN_OPT)
  set_source_files_properties(${LIFTED} PROPERTIES COMPILE_OPTIONS /Od)
endif()
target_link_options(GNomeNative PRIVATE /MAP /BASE:0x60000000 /DYNAMICBASE:NO /STACK:262144 /NXCOMPAT /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
target_link_libraries(GNomeNative PRIVATE dbghelp kernel32 user32 gdi32 advapi32 shell32 ole32 oleaut32 winmm uuid ws2_32 comdlg32 xaudio2 windowscodecs winhttp)
include(${PC}/cmake/pcrecomp_present.cmake)
pcrecomp_present(GNomeNative)
get_target_property(GNOME_SOURCES GNomeNative SOURCES)
list(FILTER GNOME_SOURCES EXCLUDE REGEX "/present(_win|_d3d)?.c$")
set_property(TARGET GNomeNative PROPERTY SOURCES "${GNOME_SOURCES}")
target_sources(GNomeNative PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/build/present_win.c" "${CMAKE_CURRENT_SOURCE_DIR}/build/present.c" "${CMAKE_CURRENT_SOURCE_DIR}/build/present_d3d.c" "${CMAKE_CURRENT_SOURCE_DIR}/build/gpu3d.c")
target_include_directories(GNomeNative PRIVATE "${PC}/runtime/present")
set_source_files_properties(native/rw_gpu_live.c ${PC}/runtime/gpu3d/gpu3d.c "${CMAKE_CURRENT_SOURCE_DIR}/build/gpu3d.c" PROPERTIES COMPILE_OPTIONS /O2)

# Offline frame qualification tool; never part of the player package.
add_executable(GNomeGpuReplay EXCLUDE_FROM_ALL native/gpu_replay.c ${PC}/runtime/gpu3d/gpu3d.c)
target_include_directories(GNomeGpuReplay PRIVATE ${PC}/runtime)
target_compile_definitions(GNomeGpuReplay PRIVATE _CRT_SECURE_NO_WARNINGS)
set_property(TARGET GNomeGpuReplay PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
target_link_libraries(GNomeGpuReplay PRIVATE d3d11 dxgi dxguid user32)

# The icon, compiled on its own: rc.exe rejects the game target's include and define flags (RC1107).
add_library(GNomeIcon OBJECT native/gnome.rc)
target_sources(GNomeNative PRIVATE $<TARGET_OBJECTS:GNomeIcon>)
