#include "Attendance/WorkTimeCalculator.h"

#include <algorithm>

namespace {
    constexpr int MinutesPerDay = 24 * 60;

    int minute(QTime time)
    {
        return time.hour() * 60 + time.minute();
    }

    int overlap(int start, int end, int otherStart, int otherEnd)
    {
        return std::max(0, std::min(end, otherEnd) - std::max(start, otherStart));
    }

    int breakMinutes(const WorkSchedule& schedule, int start, int end)
    {
        int minutes = 0;
        for (int offset : { 0, MinutesPerDay }) {
            minutes +=
                overlap(start, end, offset + minute(schedule.lunchBreakStart), offset + minute(schedule.lunchBreakEnd));
            minutes += overlap(start,
                               end,
                               offset + minute(schedule.dinnerBreakStart),
                               offset + minute(schedule.dinnerBreakEnd));
        }
        return minutes;
    }
} // namespace

namespace WorkTimeCalculator {
    ScheduleErrors validateSchedule(const WorkSchedule& schedule)
    {
        const auto invalidRange = [](QTime start, QTime end) {
            return !start.isValid() || !end.isValid() || minute(start) >= minute(end);
        };
        const bool breaksOverlap = overlap(minute(schedule.lunchBreakStart),
                                           minute(schedule.lunchBreakEnd),
                                           minute(schedule.dinnerBreakStart),
                                           minute(schedule.dinnerBreakEnd)) > 0;
        return { .workRange = invalidRange(schedule.workStartTime, schedule.workEndTime),
                 .lunchRange = invalidRange(schedule.lunchBreakStart, schedule.lunchBreakEnd) || breaksOverlap,
                 .dinnerRange = invalidRange(schedule.dinnerBreakStart, schedule.dinnerBreakEnd) || breaksOverlap,
                 .mealSubsidyTime = !schedule.mealSubsidyTime.isValid() };
    }

    bool hasValidAttendanceRange(const AttendanceRecord& record)
    {
        return record.state == RecordState::Complete && record.dayType != DayType::Leave &&
               record.arrivalTime.isValid() && record.departureTime.isValid() &&
               (record.nextDay ? minute(record.departureTime) <= minute(record.arrivalTime)
                               : minute(record.departureTime) > minute(record.arrivalTime));
    }

    bool hasValidSchedule(const WorkSchedule& schedule)
    {
        return !validateSchedule(schedule).any();
    }

    WorkTimeResult calculateWorkTimeResult(const AttendanceRecord& record)
    {
        WorkTimeResult result;
        const auto& schedule = record.schedule;
        if (!hasValidAttendanceRange(record) || !hasValidSchedule(schedule)) {
            return result;
        }

        // Anchor the standard shift to the arrival date. Only the breaks repeat after midnight.
        const int arrival = minute(record.arrivalTime);
        const int departure = minute(record.departureTime) + (record.nextDay ? MinutesPerDay : 0);
        result.totalBreakMinutes = breakMinutes(schedule, arrival, departure);
        result.actualWorkMinutes = departure - arrival - result.totalBreakMinutes;
        if (record.allWorkIsOvertime) {
            result.overtimeMinutes = result.actualWorkMinutes;
            return result;
        }

        const int start = minute(schedule.workStartTime);
        const int end = minute(schedule.workEndTime);
        result.lateMinutes = std::max(0, arrival - start);
        result.earlyLeaveMinutes = std::max(0, end - departure);
        result.standardWorkMinutes = end - start - breakMinutes(schedule, start, end);
        const int covered = overlap(arrival, departure, start, end) -
                            breakMinutes(schedule, std::max(arrival, start), std::min(departure, end));
        result.missingWorkMinutes = result.standardWorkMinutes - covered;
        result.overtimeMinutes = result.actualWorkMinutes - covered;
        return result;
    }

    WorkTimeResult applyOvertimeOffset(WorkTimeResult result, bool enabled)
    {
        if (enabled) {
            const int offsetMinutes = std::min(result.overtimeMinutes, result.missingWorkMinutes);
            result.overtimeMinutes -= offsetMinutes;
            result.missingWorkMinutes -= offsetMinutes;
        }
        return result;
    }
} // namespace WorkTimeCalculator
