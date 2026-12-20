file(GLOB ATTENDANCE_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)
file(GLOB ATTENDANCE_TEST_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/Tests")
set(CMAKE_PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>")

# Skip Visual Studio's extra configuration subdirectory when the build tree already names it.
cmake_path(GET PROJECT_BINARY_DIR FILENAME build_dir_name)
if (build_dir_name IN_LIST CMAKE_CONFIGURATION_TYPES)
    string(TOUPPER "${build_dir_name}" build_config)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${build_config} "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
endif ()

foreach (ATTENDANCE_TEST_SOURCE IN LISTS ATTENDANCE_TEST_SOURCES)
    get_filename_component(ATTENDANCE_TEST_TARGET "${ATTENDANCE_TEST_SOURCE}" NAME_WE)

    add_executable(${ATTENDANCE_TEST_TARGET}
            "${ATTENDANCE_TEST_SOURCE}"
            ${ATTENDANCE_TEST_HEADERS}
    )

    if (ATTENDANCE_TEST_TARGET MATCHES "^(WorkTimeCalculator|AttendanceSummary|AttendancePlanning)Tests$")
        set(test_group domain)
        target_link_libraries(${ATTENDANCE_TEST_TARGET} PRIVATE Attendance::Domain)
    elseif (ATTENDANCE_TEST_TARGET MATCHES "^(AttendanceSettings|AttendanceBackup|BatchAttendance)Tests$")
        set(test_group storage)
        target_link_libraries(${ATTENDANCE_TEST_TARGET} PRIVATE Attendance::Storage)
    elseif (ATTENDANCE_TEST_TARGET MATCHES "^(ApplicationThemeTests|.*UiTests)$")
        set(test_group ui)
        target_link_libraries(${ATTENDANCE_TEST_TARGET} PRIVATE Attendance::Core attendance_resources)
    else ()
        set(test_group application)
        target_link_libraries(${ATTENDANCE_TEST_TARGET} PRIVATE Attendance::Core)
    endif ()

    add_test(NAME ${ATTENDANCE_TEST_TARGET} COMMAND ${ATTENDANCE_TEST_TARGET})
    if (test_group STREQUAL "ui")
        set_tests_properties(${ATTENDANCE_TEST_TARGET} PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins"
                RESOURCE_LOCK desktop
        )
    endif ()
    set_tests_properties(${ATTENDANCE_TEST_TARGET} PROPERTIES
            LABELS "${test_group}"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
            TIMEOUT 30
    )
endforeach ()
