#pragma once
#include "Settings/AttendanceSettings.h"

class QWidget;

namespace AnomalyDialog {
    [[nodiscard]] QMap<QDate, QStringList>
        issues(const AttendanceSettings::RecordRange& data, QDate first, QDate today);
    [[nodiscard]] bool open(QWidget* parent, QDate month, const AttendanceSettings::GlobalSettings& settings);
}
