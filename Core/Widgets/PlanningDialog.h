#pragma once
#include "Settings/AttendanceSettings.h"

class QWidget;

namespace PlanningDialog {
    void open(QWidget* parent, QDate month, const AttendanceSettings::GlobalSettings& settings);
}
