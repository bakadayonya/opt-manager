cmake_minimum_required(VERSION 3.20)
project(opt-manager VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_executable(opt-manager
  src/main.cpp
  src/cli.cpp
  src/config.cpp
  src/fsutil.cpp
  src/json.cpp
  src/line_edit.cpp
  src/manager.cpp
  src/model.cpp
  src/package.cpp
  src/repl.cpp
  src/ui.cpp
)

target_include_directories(opt-manager PRIVATE src)

if(MSVC)
  target_compile_options(opt-manager PRIVATE /W4 /utf-8)
else()
  target_compile_options(opt-manager PRIVATE -Wall -Wextra)
endif()

install(TARGETS opt-manager RUNTIME DESTINATION bin)
