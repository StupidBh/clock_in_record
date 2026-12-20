#pragma once
#include "Attendance/AttendanceStatistics.h"

class QWidget;

namespace ShiftWarnings {
    [[nodiscard]] QString summary(const QList<ShiftOverlap>& overlaps);
    [[nodiscard]] bool confirm(QWidget* parent, const QList<ShiftOverlap>& overlaps);
} // namespace ShiftWarnings
