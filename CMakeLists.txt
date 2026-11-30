# =============================================================================
# Dustbowl (Vagabond Dog 2015, the Steam release; Adventure Game Studio 3.3.3)
# - static recompilation host
# (32-bit, MSVC or clang-cl x86, on pcrecomp's runtime/native32)
#
#   py -3 run_lift.py        # -> src/recomp/gen/  (needs work/Dustbowl.exe, work/functions.json)
#   build.cmd                # vcvarsall amd64_x86 + CMake + Ninja -> build/dustbowl.exe
#   build\dustbowl.exe --run --game <the installed game>
# =============================================================================
cmake_minimum_required(VERSION 3.20)
# The C runtime linked in: a test VM has no 32-bit VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(dustbowl C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "the host must be 32-bit: use build.cmd (vcvarsall amd64_x86)")
endif()
if(NOT MSVC)
  message(FATAL_ERROR "runtime/native32 is MSVC x86 inline assembly (MSVC or clang-cl)")
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(PCRECOMP "${CMAKE_SOURCE_DIR}/../pcrecomp" CACHE PATH "pcrecomp checkout")
include(${PCRECOMP}/cmake/pcrecomp_gen.cmake)
file(STRINGS ${PCRECOMP}/runtime/native32/native32.h HAS_SHIM_VA REGEX "native32_on_present_take")
if(NOT HAS_SHIM_VA)
  message(FATAL_ERROR "pcrecomp at ${PCRECOMP} is older than this game needs (native32_shim_va: "
                      "GetProcAddress answered with native32's DirectDraw): git -C ${PCRECOMP} pull")
endif()

add_executable(dustbowl
  src/runtime/host.c
  src/runtime/remaster.c
  ${PCRECOMP}/runtime/native32/native32.c
  ${PCRECOMP}/runtime/native32/modules32.c
  ${PCRECOMP}/runtime/native32/regbox32.c
  ${PCRECOMP}/runtime/recomp32/image_loader.c
  ${PCRECOMP}/runtime/recomp32/recomp_trace.c
)
# The generated C at /Od (-DPCRECOMP_GEN_OPT=ON for /O2). DUSTBOWL_GEN_OPTIONS adds
# options for it alone (a ;-list).
set(DUSTBOWL_GEN_OPTIONS "" CACHE STRING "extra compile options for the generated C")
pcrecomp_gen_sources(dustbowl OPTIONS ${DUSTBOWL_GEN_OPTIONS})
target_include_directories(dustbowl PRIVATE
  src/runtime src/recomp/gen ${PCRECOMP}/runtime/native32 ${PCRECOMP}/runtime/recomp32)
target_compile_definitions(dustbowl PRIVATE RECOMP_RETADDR=0u _CRT_SECURE_NO_WARNINGS
                                          RECOMP_FLAT_MEMORY RECOMP_LOCAL_REGS)
# Linked high and not relocatable, so the guest's 0x00400000..0x00387000 is
# free. /NXCOMPAT is load-bearing: a native call into guest code faults, and
# that fault is the callback trampoline. The first thread's 256 KB stack fits
# below the image (native32_hold_image); the lifted code runs on a 16 MB one.
target_link_options(dustbowl PRIVATE /BASE:0x60000000 /FIXED:NO /DYNAMICBASE:NO
                                   /NXCOMPAT /LARGEADDRESSAWARE /STACK:0x40000
                                   /MANIFESTUAC:NO)
set_source_files_properties(src/runtime/host.c src/runtime/remaster.c PROPERTIES COMPILE_OPTIONS "/W3")
target_link_libraries(dustbowl PRIVATE user32 gdi32 kernel32 advapi32 winmm ole32 uuid dxguid psapi)

# pcrecomp's shared presenter (docs/PRESENT.md): the window, F10, F11, the
# scalings, the ini and the pad. The game's frames reach it through
# native32_on_present_take (remaster.c).
include(${PCRECOMP}/cmake/pcrecomp_present.cmake)
pcrecomp_present(dustbowl)

option(DUSTBOWL_TRACE "record a ring buffer of lifted function entries" OFF)
if(DUSTBOWL_TRACE)
  target_compile_definitions(dustbowl PRIVATE RECOMP_TRACE=1)
endif()
