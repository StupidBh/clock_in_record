#pragma once
#include "Settings/AttendanceSettings.h"

class QWidget;

namespace AnomalyDialog {
    [[nodiscard]] QMap<QDate, QStringList>
        issues(const AttendanceSettings::RecordRange& data, QDate first, QDate today, const ShiftCycle& cycle = { });
    [[nodiscard]] bool open(QWidget* parent, QDate month, const AttendanceSettings::GlobalSettings& settings);
}
