cmake_minimum_required (VERSION 3.20)

set(basename "daemon")
project(${basename} C CXX ASM)

litehen_module_prologue(C_STANDARD 11 CXX_STANDARD 20)

set(D_CWD "${CMAKE_CURRENT_SOURCE_DIR}")
litehen_output_dirs()
set(D_SRC ${D_CWD}/source)

add_executable(${PROJECT_NAME})
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "${PROJECT_NAME}.elf")

# Finalize main target sources
target_compile_options(${PROJECT_NAME} PUBLIC
	$<$<COMPILE_LANGUAGE:C>:${C_DEFS} ${C_FLAGS}>
	$<$<COMPILE_LANGUAGE:CXX>:${CXX_DEFS} ${CXX_FLAGS}>
	$<$<COMPILE_LANGUAGE:ASM>:${ASM_FLAGS}>
)

file(GLOB SrcFiles CONFIGURE_DEPENDS ${D_SRC}/*.c ${D_SRC}/*.cpp ${D_SRC}/../include/*.h ${D_SRC}/../include/*.hpp ${D_SRC}/*.s ${LITEHEN_THIRD_PARTY_DIR}/cjson/*.cpp ${LITEHEN_THIRD_PARTY_DIR}/cjson/*.hpp)

set(CMAKE_C_FLAGS "${LITEHEN_PS5_TARGET_FLAGS} ")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-keyword-macro -fPIC -fPIE -march=znver2 -Wall -Werror -fstack-protector-all")
set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS} -gfull -gdwarf-2 -pedantic -pedantic-errors")

target_sources(${PROJECT_NAME} PRIVATE ${SrcFiles} "${LITEHEN_COMMON_DIR}/elfldr_remote.c")
# .incbin in embedded_payloads.c is invisible to the compiler dependency scanner.
# Without OBJECT_DEPENDS, embedded payload rebuilds do not re-embed into daemon.elf.
if(DEFINED LITEHEN_OUT_BIN)
	set(_litehen_util_elf "${LITEHEN_OUT_BIN}/util.elf")
	set(_litehen_elfldr_elf "${LITEHEN_OUT_BIN}/litehen_elfldr.elf")
else()
	set(_litehen_util_elf "${PROJECT_ROOT}/bin/util.elf")
	set(_litehen_elfldr_elf "${PROJECT_ROOT}/bin/litehen_elfldr.elf")
endif()
set_source_files_properties(
	${D_SRC}/embedded_payloads.c
	PROPERTIES OBJECT_DEPENDS
		"${LITEHEN_OUT_BIN}/shellui.elf;${_litehen_util_elf};${_litehen_elfldr_elf}"
)
target_compile_definitions(${PROJECT_NAME} PRIVATE
		LITEHEN_SHELLUI_ELF="${LITEHEN_OUT_BIN}/shellui.elf"
		LITEHEN_UTIL_ELF="${_litehen_util_elf}"
		LITEHEN_ELFLDR_ELF="${_litehen_elfldr_elf}"
)
litehen_target_debug_define(${PROJECT_NAME})
target_include_directories(${PROJECT_NAME} PRIVATE
	"${D_CWD}/include"
	"${LITEHEN_THIRD_PARTY_DIR}/cjson"
	"${PROJECT_ROOT}/liblitehen_settings/include"
	"${PROJECT_ROOT}/liblitehen_ipc/include"
	"${PROJECT_ROOT}/liblitehen_proc/include"
	"${PROJECT_ROOT}/liblitehen_fps/include"
	"${PROJECT_ROOT}/liblitehen_platform/include"
	"${PROJECT_ROOT}/liblitehen_sprx/include"
	"${PROJECT_ROOT}/include"
)
target_link_directories	(${PROJECT_NAME} PUBLIC "${LITEHEN_PS5_STUB_DIR}")
add_dependencies(${PROJECT_NAME} litehen_version util litehen_elfldr_server NineS shellui hijacker litehen_settings litehen_ipc litehen_proc litehen_fps litehen_platform litehen_ready litehen_elfldr litehen_sprx)
# Supervises private :9020 via external :9021, then restarts embedded util via :9020.
target_link_libraries	(${PROJECT_NAME} PUBLIC litehen_ipc litehen_settings litehen_proc litehen_fps litehen_platform litehen_ready litehen_elfldr litehen_sprx hijacker SceSystemService SceNotification SceUserService SceNetCtl SceSysCore kernel_sys NineS)

litehen_strip_debug(${PROJECT_NAME})
