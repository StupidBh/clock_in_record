#pragma once
#include "Settings/AttendanceSettings.h"

class QWidget;

namespace AnomalyDialog {
    [[nodiscard]] bool open(QWidget* parent, QDate month, const AttendanceSettings::GlobalSettings& settings);
}
