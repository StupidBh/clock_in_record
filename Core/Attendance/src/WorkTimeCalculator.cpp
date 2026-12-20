#include "Attendance/WorkTimeCalculator.h"

#include <algorithm>

namespace {
    constexpr int MinutesPerDay = 24 * 60;

    int minute(const QTime time)
    {
        return time.hour() * 60 + time.minute();
    }

    int overlap(const int start, const int end, const int otherStart, const int otherEnd)
    {
        return std::max(0, std::min(end, otherEnd) - std::max(start, otherStart));
    }

    int breakMinutes(const WorkSchedule& schedule, const int start, const int end)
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
        const auto invalidRange = [](const QTime start, const QTime end) {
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
               AttendanceRecords::validIntervals(record) &&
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
        const int start = minute(schedule.workStartTime);
        const int end = minute(schedule.workEndTime);
        const auto leaveMinutes = [&](const int from, const int to) {
            int minutes = 0;
            for (const auto& leave : record.details.leave) {
                minutes += overlap(from, to, leave.start, leave.end) -
                           breakMinutes(schedule, std::max(from, leave.start), std::min(to, leave.end));
            }
            return minutes;
        };
        int covered = 0;
        for (const auto [from, to] : AttendanceRecords::punchIntervals(record)) {
            const int rest = breakMinutes(schedule, from, to);
            const int leave = leaveMinutes(from, to);
            result.totalBreakMinutes += rest;
            result.actualWorkMinutes += to - from - rest - leave;
            covered += overlap(from, to, start, end) -
                       breakMinutes(schedule, std::max(from, start), std::min(to, end)) - leave;
        }
        if (record.allWorkIsOvertime) {
            result.overtimeMinutes = result.actualWorkMinutes;
            return result;
        }

        const auto required = [&](const int from, const int to) {
            return std::max(0, to - from) - breakMinutes(schedule, from, to) - leaveMinutes(from, to);
        };
        result.lateMinutes = required(start, std::min(arrival, end));
        result.earlyLeaveMinutes = required(std::max(departure, start), end);
        result.leaveMinutes = leaveMinutes(start, end);
        result.standardWorkMinutes = end - start - breakMinutes(schedule, start, end) - result.leaveMinutes;
        result.missingWorkMinutes = result.standardWorkMinutes - covered;
        result.overtimeMinutes = result.actualWorkMinutes - covered;
        return result;
    }

    int workedUntil(AttendanceRecord shift, int minuteFromArrivalDate)
    {
        if (shift.state != RecordState::Pending || minuteFromArrivalDate < 0 || minuteFromArrivalDate >= 2880) {
            return 0;
        }
        // At the minute of a return the new segment has no duration yet. Keep earlier segments visible.
        auto& gaps = shift.details.gaps;
        while (!gaps.isEmpty() && minuteFromArrivalDate <= gaps.last().end) {
            minuteFromArrivalDate = std::min(minuteFromArrivalDate, gaps.takeLast().start);
        }
        shift.state = RecordState::Complete;
        shift.nextDay = minuteFromArrivalDate >= 1440;
        shift.departureTime = QTime(0, 0).addSecs(minuteFromArrivalDate * 60);
        return calculateWorkTimeResult(shift).actualWorkMinutes;
    }

    WorkTimeResult applyOvertimeOffset(WorkTimeResult result, const bool enabled)
    {
        if (enabled) {
            const int offsetMinutes = std::min(result.overtimeMinutes, result.missingWorkMinutes);
            result.overtimeMinutes -= offsetMinutes;
            result.missingWorkMinutes -= offsetMinutes;
        }
        return result;
    }
} // namespace WorkTimeCalculator
