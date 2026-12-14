#pragma once
#include "Settings/AttendanceSettings.h"
class QWidget;

namespace AnnualStatisticsDialog {
    void showYear(QWidget* parent, int year, const AttendanceSettings::GlobalSettings& settings);
}
