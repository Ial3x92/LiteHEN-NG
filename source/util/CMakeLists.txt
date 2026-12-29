cmake_minimum_required (VERSION 3.20)

set(basename "util")

project(${basename} C CXX ASM)

litehen_module_prologue(C_STANDARD 11 CXX_STANDARD 20)

set(D_CWD "${CMAKE_CURRENT_SOURCE_DIR}")
litehen_output_dirs()
set(D_SRC ${D_CWD}/source)

add_executable(${PROJECT_NAME})
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "util.elf")

target_compile_options(${PROJECT_NAME} PUBLIC
	$<$<COMPILE_LANGUAGE:C>:${C_DEFS} ${C_FLAGS}>
	$<$<COMPILE_LANGUAGE:CXX>:${CXX_DEFS} ${CXX_FLAGS}>
	$<$<COMPILE_LANGUAGE:ASM>:${ASM_FLAGS}>
)

# MODIFICA: Raccoglie i file escludendo shadowmount_main.cpp e la cartella 'sync'
file(GLOB RawSrcFiles CONFIGURE_DEPENDS
  ${D_SRC}/*.c
  ${D_SRC}/*.cpp
  ${D_SRC}/cheats/*.c
  ${D_SRC}/cheats/*.cpp
  ${D_SRC}/saves/*.cpp
  ${LITEHEN_THIRD_PARTY_DIR}/cheat_support/*.c
  ${D_SRC}/../include/*.h
  ${D_SRC}/../include/*.hpp
  ${D_SRC}/*.s
  ${LITEHEN_THIRD_PARTY_DIR}/cjson/*.cpp
  ${LITEHEN_THIRD_PARTY_DIR}/cjson/*.hpp
)

set(SrcFiles "")
foreach(FILE_PATH ${RawSrcFiles})
  if(NOT FILE_PATH MATCHES "shadowmount_main.cpp")
    list(APPEND SrcFiles ${FILE_PATH})
  endif()
endforeach()

# The PS5 payload SDK does not ship libsqlite3, so the public-domain
# amalgamation is vendored and compiled like the rest of third_party.
set(LITEHEN_SQLITE_SOURCES "${LITEHEN_THIRD_PARTY_DIR}/sqlite/sqlite3.c")

set(CMAKE_C_FLAGS "${LITEHEN_PS5_TARGET_FLAGS} ")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-keyword-macro -fPIC -fPIE -march=znver2 -Wall -Werror -fstack-protector-all -Wno-unused-const-variable -Wno-deprecated-declarations")
set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS} -gfull -gdwarf-2 -pedantic -pedantic-errors")

target_sources(${PROJECT_NAME} PRIVATE 
  ${SrcFiles} 
  ${LITEHEN_SQLITE_SOURCES}
  "${LITEHEN_COMMON_DIR}/elfldr_remote.c"
)

litehen_target_debug_define(${PROJECT_NAME})

target_include_directories(${PROJECT_NAME} PRIVATE
  "${D_CWD}/include"
  "${LITEHEN_THIRD_PARTY_DIR}/cjson"
  # miniz / sha256 / mc4 headers live beside their vendored .c files.
  "${LITEHEN_THIRD_PARTY_DIR}/cheat_support"
  "${LITEHEN_THIRD_PARTY_DIR}/keystone/include"
  "${PROJECT_ROOT}/libhijacker/include"
  "${PROJECT_ROOT}/liblitehen_settings/include"
  "${PROJECT_ROOT}/liblitehen_ipc/include"
  "${PROJECT_ROOT}/liblitehen_proc/include"
  "${PROJECT_ROOT}/liblitehen_platform/include"
  "${PROJECT_ROOT}/liblitehen_payload/include"
  "${PROJECT_ROOT}/liblitehen_elfldr/include"
  "${PROJECT_ROOT}/include"
)

# CBC for MC4 / ShnExt AES
target_compile_definitions(${PROJECT_NAME} PRIVATE CBC=1)

# libcurl + certificati radice (da pacbrew, come OnionHEN): servono solo al
# download dei trucchi del singolo gioco. Il catalogo completo resta disabilitato.
set(LITEHEN_CURL_ROOT "${PS5_PAYLOAD_SDK}/target/user/homebrew")
set(LITEHEN_CURL_CA_BUNDLE "${LITEHEN_CURL_ROOT}/etc/ca-bundle.crt")
if(NOT EXISTS "${LITEHEN_CURL_ROOT}/include/curl/curl.h" OR
   NOT EXISTS "${LITEHEN_CURL_ROOT}/lib/libcurl.a" OR
   NOT EXISTS "${LITEHEN_CURL_CA_BUNDLE}")
	message(FATAL_ERROR
		"PS5 payload SDK libcurl and CA bundle are required for the cheat download "
		"(looked in ${LITEHEN_CURL_ROOT}).")
endif()

target_compile_definitions(${PROJECT_NAME} PRIVATE
	CURL_STATICLIB
	LITEHEN_CURL_CA_BUNDLE="${LITEHEN_CURL_CA_BUNDLE}"
)

target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE
	"${LITEHEN_CURL_ROOT}/include")
target_include_directories(${PROJECT_NAME} PRIVATE
  "${LITEHEN_THIRD_PARTY_DIR}/sqlite")

# Il pacchetto di certificati è incluso con .incbin, invisibile al controllo
# delle dipendenze del compilatore.
set_source_files_properties(
	"${D_SRC}/cheats/game_cheat_download.cpp"
	PROPERTIES OBJECT_DEPENDS "${LITEHEN_CURL_CA_BUNDLE}"
)

# Upstream compilation profiles for third-party modules.
set_source_files_properties(${LITEHEN_SQLITE_SOURCES}
  PROPERTIES COMPILE_FLAGS
  "-Wno-error -Wno-unused-parameter -Wno-sign-compare -Wno-unused-function")

target_link_directories(${PROJECT_NAME} PUBLIC
  "${LITEHEN_PS5_STUB_DIR}"
  "${LITEHEN_THIRD_PARTY_DIR}/keystone/lib"
  "${LITEHEN_CURL_ROOT}/lib"
  "${PS5_PAYLOAD_SDK}/target/lib"
)

add_dependencies(${PROJECT_NAME} hijacker litehen_settings litehen_ipc litehen_proc litehen_platform litehen_payload litehen_ready litehen_elfldr)

# keystone: ShnExt ASM only
target_link_libraries(${PROJECT_NAME} PUBLIC
    litehen_ipc
    litehen_settings
    litehen_proc
    litehen_platform
    litehen_payload
    litehen_ready
    litehen_elfldr
    keystone
    hijacker
    SceSystemService
    SceUserService
    SceAppInstUtil
    SceNotification
    SceNetCtl
    SceNet
    SceFsInternalForVsh
    kernel_sys
    # Download trucchi per singolo gioco (libcurl da pacbrew)
    curl
    psl
    ssl
    crypto
    zstd
    z
)

set_source_files_properties(
  ${LITEHEN_THIRD_PARTY_DIR}/cheat_support/aes.c
  ${LITEHEN_THIRD_PARTY_DIR}/cheat_support/base64.c
  ${LITEHEN_THIRD_PARTY_DIR}/cheat_support/miniz.c
  ${LITEHEN_THIRD_PARTY_DIR}/cheat_support/sha256.c
  PROPERTIES COMPILE_FLAGS "-Wno-error -Wno-unused-function -Wno-sign-compare -Wno-unused-parameter"
)

# DISABILITATO: Rimosso il file zip_archive poiché legato alle funzioni sync
# set_source_files_properties(
#   ${D_SRC}/cheats/sync/zip_archive.cpp
#   PROPERTIES COMPILE_FLAGS "-Wno-error -Wno-unused-function -Wno-sign-compare -Wno-unused-parameter"
# )

file(GLOB CHEAT_ENGINE_SRCS CONFIGURE_DEPENDS ${D_SRC}/cheats/*.c)
set_source_files_properties(${CHEAT_ENGINE_SRCS} PROPERTIES
  COMPILE_FLAGS "-Wno-error -Wno-unused-parameter -Wno-sign-compare"
)

litehen_strip_debug(${PROJECT_NAME})
