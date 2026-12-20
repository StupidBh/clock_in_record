#pragma once
#include "Attendance/AttendanceTypes.h"

namespace WorkTimeCalculator {
    struct ScheduleErrors
    {
        bool workRange;
        bool lunchRange;
        bool dinnerRange;
        bool mealSubsidyTime;

        [[nodiscard]] bool any() const { return workRange || lunchRange || dinnerRange || mealSubsidyTime; }
    };

    [[nodiscard]] ScheduleErrors validateSchedule(const WorkSchedule& schedule);
    [[nodiscard]] bool hasValidAttendanceRange(const AttendanceRecord& record);
    [[nodiscard]] bool hasValidSchedule(const WorkSchedule& schedule);
    [[nodiscard]] WorkTimeResult calculateWorkTimeResult(const AttendanceRecord& record);
    [[nodiscard]] int workedUntil(AttendanceRecord shift, int minuteFromArrivalDate);
    [[nodiscard]] WorkTimeResult applyOvertimeOffset(WorkTimeResult result, bool enabled);
} // namespace WorkTimeCalculator
