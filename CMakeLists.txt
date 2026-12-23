# =============================================================================
# Road Rash (Papyrus / Electronic Arts, 1996) - static recompilation host (32-bit, MSVC x86)
#
#   py -3 tools/rebase.py && py -3 tools/catalog.py && py -3 run_lift.py
#   build.cmd                # vcvarsall amd64_x86 + CMake + Ninja -> build/roadrash.exe
#   build\roadrash.exe --run
# =============================================================================
cmake_minimum_required(VERSION 3.20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(roadrash C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "the host must be 32-bit: use build.cmd (vcvarsall amd64_x86)")
endif()
if(NOT MSVC)
  message(FATAL_ERROR "runtime/native32 is MSVC x86 inline assembly")
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(PCRECOMP "${CMAKE_SOURCE_DIR}/../pcrecomp" CACHE PATH "pcrecomp checkout")
# The generated C at /O1 by default (60 fps, the game's own cap, and a minute
# to build on the farm). -DPCRECOMP_GEN_OPT=OFF -DRR_GEN_OPTIONS= for /Od.
# The window for softdd's fullscreen modes: pcrecomp's presenter (runtime/present).
include("${PCRECOMP}/cmake/pcrecomp_present.cmake")
option(PCRECOMP_GEN_OPT "optimise the generated C" ON)
include(${PCRECOMP}/cmake/pcrecomp_gen.cmake)

add_executable(roadrash
  src/runtime/host.c
  src/runtime/softdd.c
  src/runtime/avi.c
  src/runtime/raster.c
  src/runtime/window.c
  ${PCRECOMP}/runtime/native32/native32.c
  ${PCRECOMP}/runtime/native32/modules32.c
  ${PCRECOMP}/runtime/native32/regbox32.c
  ${PCRECOMP}/runtime/recomp32/image_loader.c
  ${PCRECOMP}/runtime/recomp32/recomp_trace.c
)
set(RR_GEN_OPTIONS "/O1" CACHE STRING "extra compile options for the generated C (e.g. /O1)")
pcrecomp_gen_sources(roadrash OPTIONS ${RR_GEN_OPTIONS})
# A chunk over 8 MB (another port had one: dozens of alias entries into one
# big body, each lifted to its end) stalls clang-cl at /O1: /Od for those.
foreach(f ${PCRECOMP_GEN_SOURCES})
  file(SIZE ${f} sz)
  if(sz GREATER 8000000)
    set_property(SOURCE ${f} APPEND PROPERTY COMPILE_OPTIONS /Od)
    message(STATUS "roadrash: ${f} at /Od (${sz} bytes)")
  endif()
endforeach()
target_include_directories(roadrash PRIVATE
  src/runtime src/recomp/gen ${PCRECOMP}/runtime/native32 ${PCRECOMP}/runtime/recomp32)
target_compile_definitions(roadrash PRIVATE RECOMP_RETADDR=0u _CRT_SECURE_NO_WARNINGS
                                    RECOMP_FLAT_MEMORY RECOMP_LOCAL_REGS)
# Linked high and not relocatable, so the guest's 0x00400000..0x004D8000 (ROADRASH.EXE)
# is free. /NXCOMPAT is load-bearing: a
# native call into guest code faults, and that fault is the callback
# trampoline. A 256 KB first stack (native32_hold_image); the guest runs on a
# 16 MB thread.
target_link_options(roadrash PRIVATE /BASE:0x70000000 /FIXED:NO /DYNAMICBASE:NO
                              /NXCOMPAT /LARGEADDRESSAWARE /STACK:0x40000
                              /MANIFESTUAC:NO)
set_source_files_properties(src/runtime/host.c src/runtime/softdd.c src/runtime/avi.c src/runtime/raster.c src/runtime/window.c PROPERTIES COMPILE_OPTIONS "/W3")
pcrecomp_present(roadrash)
target_link_libraries(roadrash PRIVATE user32 gdi32 shell32 kernel32 advapi32 winmm ole32 uuid dxguid psapi dsound ddraw vfw32 version comctl32 comdlg32)

option(RR_TRACE "record a ring buffer of lifted function entries" OFF)
if(RR_TRACE)
  target_compile_definitions(roadrash PRIVATE RECOMP_TRACE=1)
endif()
