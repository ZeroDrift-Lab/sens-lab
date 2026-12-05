cmake_minimum_required(VERSION 3.16)
project(SensLab VERSION 1.0.0 LANGUAGES C CXX)

# Link the C/C++ runtime statically so senslab.exe runs on any Windows PC without
# installing the Visual C++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# raylib 5.5: use an installed copy if there is one, otherwise download and build it.
find_package(raylib 5.5 QUIET)
if(NOT raylib_FOUND)
  include(FetchContent)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(raylib)
endif()

add_executable(senslab src/main.cpp src/model.hpp src/shaders.hpp)
target_link_libraries(senslab PRIVATE raylib)

# raylib bundles GLFW; including its header lets us switch on raw mouse input explicitly.
if(DEFINED raylib_SOURCE_DIR AND EXISTS "${raylib_SOURCE_DIR}/src/external/glfw/include")
  target_include_directories(senslab PRIVATE "${raylib_SOURCE_DIR}/src/external/glfw/include")
  target_compile_definitions(senslab PRIVATE SENSLAB_RAW_GLFW)
endif()

if(WIN32)
  enable_language(RC)
  target_sources(senslab PRIVATE res/senslab.rc)                 # app icon (exe, taskbar, window)
  set_target_properties(senslab PROPERTIES WIN32_EXECUTABLE ON)   # no console window
  if(MSVC)
    target_link_options(senslab PRIVATE /ENTRY:mainCRTStartup)
  elseif(MINGW)
    target_link_options(senslab PRIVATE -static)                  # no MinGW DLLs needed
  endif()
endif()
if(APPLE)
  target_link_libraries(senslab PRIVATE "-framework IOKit" "-framework Cocoa" "-framework OpenGL")
endif()

# Model tests (no graphics needed): cmake -DSENSLAB_TESTS=ON
option(SENSLAB_TESTS "Build the sensitivity model tests" OFF)
if(SENSLAB_TESTS)
  add_executable(test_model tests/test_model.cpp)
  target_include_directories(test_model PRIVATE src)
  enable_testing()
  add_test(NAME model COMMAND test_model)
endif()
