cmake_minimum_required(VERSION 3.20)
set(basename "litehen_sprx")
project(${basename} C CXX)
set(D_CWD "${PROJECT_SOURCE_DIR}")
litehen_module_prologue(C_STANDARD 11 CXX_STANDARD 20)
add_library(${PROJECT_NAME} STATIC
  source/ptrace_sprx_runtime.cpp
  source/sprx_loader.cpp
  source/sprx_catalog.cpp
  source/sprx_plugin_manager.cpp
)
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "${PROJECT_NAME}")
set(CMAKE_C_FLAGS "${LITEHEN_PS5_TARGET_FLAGS_MARCH} -fPIC -fstack-protector-all")
set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS} -O2 -Wall -Wextra -Werror -fno-exceptions")
target_include_directories(${PROJECT_NAME}
  PUBLIC  "${D_CWD}/include"
  PRIVATE "${D_CWD}/../include"
  "${PROJECT_ROOT}/liblitehen_proc/include"
  "${PROJECT_ROOT}/liblitehen_elfldr/include"
  "${PROJECT_ROOT}/liblitehen_platform/include"
  "${PROJECT_ROOT}/liblitehen_settings/include"
)
target_link_libraries(${PROJECT_NAME}
  litehen_proc
  litehen_elfldr
)
