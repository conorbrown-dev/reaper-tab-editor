cmake_minimum_required(VERSION 3.20)
project(reaper_tabeditor CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT so the DLL has no runtime dependency to ship.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT WIN32)
  message(FATAL_ERROR "This first version targets Windows only (Win32/GDI).")
endif()

# REAPER loads any DLL in UserPlugins whose name starts with "reaper_".
add_library(reaper_tabeditor SHARED
  src/main.cpp
  src/reaper_api.cpp
  src/tab_model.cpp
  src/library_profile.cpp
  src/tab_window.cpp
)
target_compile_definitions(reaper_tabeditor PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_link_libraries(reaper_tabeditor PRIVATE user32 gdi32)
if(MSVC)
  target_compile_options(reaper_tabeditor PRIVATE /W4 /wd4100)
endif()

# Unit tests for the string/fret assignment logic (no REAPER needed).
add_executable(tab_model_test tests/test_model.cpp src/tab_model.cpp src/library_profile.cpp)
enable_testing()
add_test(NAME tab_model_test COMMAND tab_model_test)
