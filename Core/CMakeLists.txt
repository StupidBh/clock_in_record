add_library(attendance_domain STATIC)
add_library(Attendance::Domain ALIAS attendance_domain)
target_sources(attendance_domain
        PRIVATE
        Attendance/src/AttendanceFormatter.cpp
        Attendance/src/AttendanceStatistics.cpp
        Attendance/src/AttendanceTypes.cpp
        Attendance/src/MonthlyCsv.cpp
        Attendance/src/WorkTimeCalculator.cpp
        PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES
        Attendance/AttendanceFormatter.h
        Attendance/AttendanceStatistics.h
        Attendance/AttendanceTypes.h
        Attendance/MonthlyCsv.h
        Attendance/WorkTimeCalculator.h
)
target_link_libraries(attendance_domain PUBLIC attendance_project_options Qt6::Core)

add_library(attendance_storage STATIC)
add_library(Attendance::Storage ALIAS attendance_storage)
target_sources(attendance_storage
        PRIVATE
        Settings/src/AttendanceBackup.cpp
        Settings/src/AttendanceSettings.cpp
        Settings/src/BatchAttendance.cpp
        Settings/src/DetailCodec.cpp
        Settings/src/PersonalPlan.cpp
        Settings/DetailCodec.h
        PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES
        Settings/AttendanceBackup.h
        Settings/AttendanceSettings.h
        Settings/BatchAttendance.h
        Settings/PersonalPlan.h
)
target_link_libraries(attendance_storage PUBLIC Attendance::Domain)

add_library(attendance_core STATIC)
add_library(Attendance::Core ALIAS attendance_core)

target_sources(attendance_core
        PRIVATE
        Application/src/AttendanceMainWindow.cpp
        Application/src/SingleInstance.cpp
        Application/src/Theme.cpp
        Calendar/src/CalendarNavigationBar.cpp
        Calendar/src/CalendarPresentation.cpp
        Calendar/src/CustomCalendarWidget.cpp
        Settings/src/GlobalSettingsDialog.cpp
        Settings/src/TimeSettingDialog.cpp
        Widgets/src/AnnualStatisticsDialog.cpp
        Widgets/src/AnomalyDialog.cpp
        Widgets/src/BackupDialog.cpp
        Widgets/src/BatchEditDialog.cpp
        Widgets/src/CollapsibleGroupBox.cpp
        Widgets/src/DaySegmentsDialog.cpp
        Widgets/src/MonthlyStatisticsPanel.cpp
        Widgets/src/PersonalDialog.cpp
        Widgets/src/PlanningDialog.cpp
        Widgets/src/RecordSearch.cpp
        Widgets/src/ReportCharts.cpp
        Widgets/src/ShiftWarnings.cpp
        Widgets/src/TodayAttendancePanel.cpp
        Widgets/src/WorkPolicyDialog.cpp
        PUBLIC FILE_SET HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}" FILES
        Application/AttendanceMainWindow.h
        Application/SingleInstance.h
        Application/Theme.h
        Calendar/CalendarNavigationBar.h
        Calendar/CalendarPresentation.h
        Calendar/CustomCalendarWidget.h
        Settings/GlobalSettingsDialog.h
        Settings/TimeSettingDialog.h
        Widgets/AnnualStatisticsDialog.h
        Widgets/AnomalyDialog.h
        Widgets/BackupDialog.h
        Widgets/BatchEditDialog.h
        Widgets/CollapsibleGroupBox.h
        Widgets/DaySegmentsDialog.h
        Widgets/MonthlyStatisticsPanel.h
        Widgets/PersonalDialog.h
        Widgets/PlanningDialog.h
        Widgets/RecordSearch.h
        Widgets/ReportCharts.h
        Widgets/ShiftWarnings.h
        Widgets/TodayAttendancePanel.h
        Widgets/WorkPolicyDialog.h
)

target_link_libraries(attendance_core PUBLIC Attendance::Storage Qt6::Network Qt6::Widgets)

set(RESOURCE_DIR "${CMAKE_SOURCE_DIR}/resources")
qt_add_resources(APP_RESOURCE_SOURCES "${RESOURCE_DIR}/resources.qrc")
add_library(attendance_resources OBJECT ${APP_RESOURCE_SOURCES})
target_link_libraries(attendance_resources PRIVATE attendance_project_options Qt6::Core)

set(APP_PLATFORM_SOURCES "")
if (WIN32)
    set(ICON_PATH "${RESOURCE_DIR}/Icons/logo.ico")
    if (EXISTS "${ICON_PATH}")
        cmake_path(NATIVE_PATH ICON_PATH NORMALIZE NATIVE_ICON_PATH)
        string(REPLACE "\\" "\\\\" ESCAPED_ICON_PATH "${NATIVE_ICON_PATH}")
        configure_file(
                "${RESOURCE_DIR}/app_icon.rc.in"
                "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc"
                @ONLY
        )
        list(APPEND APP_PLATFORM_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc")
    else ()
        message(WARNING "Icon file not found: ${ICON_PATH}")
    endif ()
endif ()

qt_add_executable(${PROJECT_NAME} WIN32
        Application/src/Main.cpp
        ${APP_PLATFORM_SOURCES}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
        Attendance::Core
        attendance_resources
)

set_target_properties(${PROJECT_NAME} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/$<CONFIG>"
        PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>"
)

if (WIN32)
    if (TARGET Qt6::windeployqt)
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND "$<TARGET_FILE:Qt6::windeployqt>"
                "$<IF:$<CONFIG:Debug>,--debug,--release>"
                --no-compiler-runtime
                "$<TARGET_FILE:${PROJECT_NAME}>"
                COMMENT "Deploying Qt dependency DLLs to the output directory..."
                VERBATIM
        )
    else ()
        message(WARNING "The current Qt package does not provide windeployqt; Qt dependency DLLs cannot be deployed automatically.")
    endif ()
endif ()

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
include(InstallRequiredSystemLibraries)
qt_generate_deploy_app_script(TARGET ${PROJECT_NAME} OUTPUT_SCRIPT deploy_script NO_COMPILER_RUNTIME)
install(SCRIPT ${deploy_script})
