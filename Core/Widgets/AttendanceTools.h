#pragma once
#include "Settings/AttendanceSettings.h"
class QWidget;

namespace AttendanceTools {
    bool editRange(QWidget* parent, QDate month, const WorkSchedule& schedule);
    void showYear(QWidget* parent, int year, const AttendanceSettings::GlobalSettings& settings);
}
