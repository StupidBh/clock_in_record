#pragma once
#include "Attendance/AttendanceTypes.h"

namespace WorkTimeCalculator {
    [[nodiscard]] bool hasValidAttendanceRange(const AttendanceRecord& record);
    [[nodiscard]] bool hasValidSchedule(const WorkSchedule& schedule);
    [[nodiscard]] WorkTimeResult calculateWorkTimeResult(const AttendanceRecord& record);
    [[nodiscard]] WorkTimeResult applyOvertimeOffset(WorkTimeResult result, bool enabled);
}
