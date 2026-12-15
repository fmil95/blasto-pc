cmake_minimum_required(VERSION 3.20)
project(blasto_pc C ASM_MASM)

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
add_link_options(/DEBUG /MAP /OPT:REF /OPT:ICF)
add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)

# ---- psx.dll: the native PsyQ replacement and platform layer -------------
add_library(psx SHARED
    ${PORT}/src/psx/platform.c
    ${PORT}/src/psx/libapi.c
    ${PORT}/src/psx/libetc.c
    ${PORT}/src/psx/libgpu.c
    ${PORT}/src/psx/render_soft.c
    ${PORT}/src/psx/gte.c
    ${PORT}/src/psx/libgte.c
    ${PORT}/src/psx/cd.c
    ${PORT}/src/psx/mdec.c
    ${PORT}/src/psx/pad.c
    ${PORT}/src/psx/libsnd.c
    ${PORT}/src/psx/spu.c
    ${PORT}/src/psx/audio_out.c
    ${PORT}/src/psx/card.c
    ${PORT}/src/psx/libc.c
)
target_include_directories(psx PUBLIC ${PORT}/include)
target_compile_definitions(psx PRIVATE PSX_BUILDING_DLL)
target_link_libraries(psx PRIVATE user32 gdi32 winmm xinput)

# ---- overlays: the decomp's executables as DLLs ---------------------------
# Game C is compiled as it is, with PLATFORM_PC selecting the guarded PC paths.
function(add_overlay name version)
    set(bss_asm ${CMAKE_BINARY_DIR}/${name}_bss.asm)
    add_custom_command(
        OUTPUT ${bss_asm}
        COMMAND Python3::Interpreter ${PORT}/tools/gen_bss_asm.py ${DECOMP} ${name} ${bss_asm}
        DEPENDS ${PORT}/tools/gen_bss_asm.py ${DECOMP}/config/linker_syms.${name}.txt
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
endfunction()

file(GLOB FRONTEND_C ${DECOMP}/src/frontend/*.c)
list(REMOVE_ITEM FRONTEND_C ${DECOMP}/src/frontend/bss.c)
add_overlay(frontend FRONTEND
    ${FRONTEND_C}
    ${DECOMP}/src/engine/heap.c
    ${DECOMP}/src/engine/memcard.c
    ${DECOMP}/src/boot/main.c
)

# ---- blasto.exe: the host ---------------------------------------------------
add_executable(blasto WIN32 ${PORT}/src/host/main.c)
target_link_libraries(blasto PRIVATE psx)
set_target_properties(blasto PROPERTIES LINK_FLAGS "/ENTRY:mainCRTStartup")
set_target_properties(psx frontend blasto PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_dependencies(blasto frontend)
