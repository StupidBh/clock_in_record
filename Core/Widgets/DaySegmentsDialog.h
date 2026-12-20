#pragma once
#include "Attendance/AttendanceTypes.h"
#include <optional>

class QWidget;

namespace DaySegmentsDialog {
    [[nodiscard]] std::optional<AttendanceRecord> edit(QWidget* parent, AttendanceRecord draft);
}
