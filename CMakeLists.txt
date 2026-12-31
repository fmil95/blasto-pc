cmake_minimum_required(VERSION 3.20)
project(blasto_pc C ASM_MASM)

# What the launcher shows. A release on GitHub with another tag is an update to it
# ("Beta 2" is the tag beta-2): change this for each one.
set(PORT_VERSION "Beta (hotfix 1)")

# The port is 32-bit: the game code stores pointers in s32/u32 fields.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Configure a 32-bit build: cmake -A Win32 (Visual Studio) or an x86 toolchain")
endif()
if(NOT MSVC)
    message(FATAL_ERROR "Only MSVC is set up for now")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(DECOMP ${CMAKE_SOURCE_DIR}/decomp)
set(PORT ${CMAKE_SOURCE_DIR}/port)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

add_compile_options(/W3 /utf-8 /GF- /Zi /Oy-)
add_link_options(/DEBUG /MAP /OPT:REF /OPT:ICF /LARGEADDRESSAWARE:NO) # levgrid.c: pointers below 2 GB
add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)

# ---- psx.dll: the native PsyQ replacement and platform layer -------------
add_library(psx SHARED
    ${PORT}/src/psx/platform.c
    ${PORT}/src/psx/libapi.c
    ${PORT}/src/psx/libetc.c
    ${PORT}/src/psx/libgpu.c
    ${PORT}/src/psx/render.c
    ${PORT}/src/psx/render_soft.c
    ${PORT}/src/psx/render_d3d11.c
    ${PORT}/src/psx/shot.c
    ${PORT}/src/psx/trace.c
    ${PORT}/src/psx/vsync.c
    ${PORT}/src/psx/gte.c
    ${PORT}/src/psx/exact.c
    ${PORT}/src/psx/libgte.c
    ${PORT}/src/psx/cd.c
    ${PORT}/src/psx/mdec.c
    ${PORT}/src/psx/pad.c
    ${PORT}/src/psx/binds.c
    ${PORT}/src/psx/disc.c
    ${PORT}/src/psx/nullread.c
    ${PORT}/src/psx/tween.c
    ${PORT}/src/psx/libsnd.c
    ${PORT}/src/psx/spu.c
    ${PORT}/src/psx/audio_out.c
    ${PORT}/src/psx/card.c
    ${PORT}/src/psx/libc.c
)
target_include_directories(psx PUBLIC ${PORT}/include)
target_compile_definitions(psx PRIVATE PSX_BUILDING_DLL)
target_link_libraries(psx PRIVATE user32 gdi32 winmm xinput dbghelp d3d11 dxgi d3dcompiler dxguid psapi ole32 windowscodecs)

# ---- overlays: the decomp's executables as DLLs ---------------------------
# Game C is compiled as it is, with PLATFORM_PC selecting the guarded PC paths.
# ${name}_BSS_FLAGS, if set, is passed on to gen_bss_asm.py.
function(add_overlay name version)
    set(bss_asm ${CMAKE_BINARY_DIR}/${name}_bss.asm)
    add_custom_command(
        OUTPUT ${bss_asm}
        COMMAND Python3::Interpreter ${PORT}/tools/gen_bss_asm.py ${DECOMP} ${name} ${bss_asm} ${${name}_BSS_FLAGS}
        DEPENDS ${PORT}/tools/gen_bss_asm.py ${DECOMP}/config/linker_syms.${name}.txt ${ARGN}
        COMMENT "Generating the ${name} .bss layout")
    add_library(${name} SHARED ${ARGN} ${bss_asm} ${PORT}/src/overlay/${name}_pc.c)
    target_include_directories(${name} PRIVATE ${PORT}/include ${DECOMP}/include)
    target_compile_definitions(${name} PRIVATE PLATFORM_PC NON_MATCHING VERSION_${version} main=overlay_main)
    # Old-style game C: implicit declarations and pointer/integer mixing are
    # expected; keep the warnings that point at real problems.
    target_compile_options(${name} PRIVATE
        $<$<COMPILE_LANGUAGE:C>:/wd4013 /wd4047 /wd4024 /wd4022 /wd4133 /wd4244 /wd4142 /wd4028 /wd4029 /wd4018 /wd4146 /wd4305 /wd4057 /wd4090 /wd4101 /wd4033 /wd4716>)
    target_link_libraries(${name} PRIVATE psx)
    set_target_properties(${name} PROPERTIES LINK_FLAGS "/SAFESEH:NO")
    # names the C uses for places inside other objects (see coff_alias.py)
    add_custom_command(TARGET ${name} PRE_LINK
        COMMAND Python3::Interpreter ${PORT}/tools/coff_alias.py
            ${CMAKE_CURRENT_BINARY_DIR}/${name}.dir/$<CONFIG> ${CMAKE_BINARY_DIR}/${name}_aliases.txt
        COMMENT "Naming the places inside ${name}'s objects")
endfunction()

file(GLOB FRONTEND_C ${DECOMP}/src/frontend/*.c)
list(REMOVE_ITEM FRONTEND_C ${DECOMP}/src/frontend/bss.c)
add_overlay(frontend FRONTEND
    ${FRONTEND_C}
    ${DECOMP}/src/engine/heap.c
    ${DECOMP}/src/engine/memcard.c
    ${DECOMP}/src/boot/main.c
)

# BLASTO.EXE: the game. gen_exe_refs.py lays out what its C refers to by PS1
# address without a C definition: low RAM, and the .rodata still split from
# the executable (read from the disc at start-up).
file(GLOB BLASTO_C ${DECOMP}/src/blasto/*.c)
list(REMOVE_ITEM BLASTO_C ${DECOMP}/src/blasto/bss.c ${DECOMP}/src/blasto/buffers.c)
set(blasto_BSS_FLAGS --buffers) # buffers.c is laid out with the .bss blobs
set(blasto_refs ${CMAKE_BINARY_DIR}/blasto_refs.asm)
add_custom_command(
    OUTPUT ${blasto_refs}
    COMMAND Python3::Interpreter ${PORT}/tools/gen_exe_refs.py ${DECOMP} blasto ${blasto_refs}
    DEPENDS ${PORT}/tools/gen_exe_refs.py ${BLASTO_C} ${DECOMP}/config/linker_syms.blasto.txt ${DECOMP}/config/blasto.yaml
    COMMENT "Resolving the BLASTO data references")
# gtedraw.s, the hand-written GTE drawing, becomes C instruction by instruction.
set(blasto_gte ${CMAKE_BINARY_DIR}/blasto_gte.c)
add_custom_command(
    OUTPUT ${blasto_gte}
    COMMAND Python3::Interpreter ${PORT}/tools/mips2c.py ${DECOMP}/src/blasto/gtedraw.s ${blasto_gte}
    DEPENDS ${PORT}/tools/mips2c.py ${DECOMP}/src/blasto/gtedraw.s
    COMMENT "Translating gtedraw.s")
add_overlay(blasto BLASTO
    ${BLASTO_C}
    ${blasto_gte}
    ${blasto_refs}
    ${PORT}/src/overlay/scenery.c
    ${PORT}/src/overlay/aim.c
)

# ---- blasto.exe: the host ---------------------------------------------------
# The target is blasto_host so that the BLASTO overlay can be blasto.dll.
add_executable(blasto_host WIN32 ${PORT}/src/host/main.c)
target_link_libraries(blasto_host PRIVATE psx)
set_target_properties(blasto_host PROPERTIES OUTPUT_NAME blasto PDB_NAME blasto_host
    LINK_FLAGS "/ENTRY:mainCRTStartup /MAP:$(OutDir)blasto_host.map")
set_target_properties(psx frontend blasto blasto_host PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_dependencies(blasto_host frontend blasto)

# ---- launcher.exe: video settings, then blasto.exe ---------------------------
add_executable(launcher WIN32 ${PORT}/src/launcher/main.c ${PORT}/src/launcher/controls.c
    ${PORT}/src/launcher/update.c ${PORT}/src/psx/binds.c ${PORT}/src/psx/disc.c)
target_link_libraries(launcher PRIVATE comctl32 comdlg32 gdi32 shell32 user32 winhttp xinput)
target_compile_definitions(launcher PRIVATE _CRT_SECURE_NO_WARNINGS PORT_VERSION="${PORT_VERSION}"
    PORT_BUILD="$<CONFIG>")
set_target_properties(launcher PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
# where the player puts the disc image (disc.c)
add_custom_command(TARGET launcher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:launcher>/disk)
add_dependencies(launcher blasto_host)

# the .pdb is looked for next to the program, not where it was built
foreach(program psx frontend blasto blasto_host launcher)
    target_link_options(${program} PRIVATE /PDBALTPATH:${program}.pdb)
endforeach()
