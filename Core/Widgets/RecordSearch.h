#pragma once
#include "Attendance/AttendanceTypes.h"
class QWidget;

namespace RecordSearch {
    [[nodiscard]] QDate choose(QWidget* parent, int year, const WorkSchedule& schedule);
}
