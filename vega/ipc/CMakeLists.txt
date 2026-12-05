# SPDX-License-Identifier: MIT
# Control link between the Screenatic app (UI process) and the AirPlay core (service process).
cmake_minimum_required(VERSION 3.22)
project(ScreenaticIpc VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_link_options("LINKER:--no-undefined" "LINKER:-z,defs")
endif()

find_package(turbomoduleAPI CONFIG REQUIRED)
kepler_add_turbo_module_library(ScreenaticIpc SHARED
  kepler/turbo-modules/generated/ScreenaticIpcSpec.h
  kepler/turbo-modules/generated/ScreenaticIpcSpec.cpp
  kepler/turbo-modules/ScreenaticIpc.h
  kepler/turbo-modules/ScreenaticIpc.cpp
  kepler/AutoLinkInit.cpp)
target_link_libraries(ScreenaticIpc PRIVATE pthread)
install(TARGETS ScreenaticIpc)
