cmake_minimum_required(VERSION 4.3)
project(AttendanceApp LANGUAGES CXX)

include(CTest)

if (NOT WIN32 OR NOT MSVC OR MSVC_VERSION LESS 1950 OR NOT MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "AttendanceApp requires Windows x64 and MSVC 19.50 or newer.")
endif ()

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib/$<CONFIG>")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib/$<CONFIG>")

# 查找 Qt 库
find_package(Qt6 6.11.1 EXACT REQUIRED COMPONENTS Core Widgets Network)

qt_standard_project_setup()

add_library(attendance_project_options INTERFACE)
target_compile_features(attendance_project_options INTERFACE cxx_std_23)
target_compile_options(attendance_project_options INTERFACE
        "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/W4;/permissive-;/utf-8;/Zc:__cplusplus>"
)
target_compile_definitions(attendance_project_options INTERFACE
        QT_NO_CAST_FROM_ASCII
        QT_NO_CAST_TO_ASCII
)

add_subdirectory(Core)

if (BUILD_TESTING)
    add_subdirectory(tests TestProjects)
endif ()
