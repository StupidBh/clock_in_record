#include "Attendance/WorkTimeCalculator.h"

#include <algorithm>
#include <array>

namespace {
    struct TimeRange
    {
        QTime start;
        QTime end;
    };

    bool rangesOverlap(const TimeRange& first, const TimeRange& second)
    {
        return first.start < second.end && second.start < first.end;
    }

    QTime laterTime(const QTime& first, const QTime& second)
    {
        return first > second ? first : second;
    }

    QTime earlierTime(const QTime& first, const QTime& second)
    {
        return first < second ? first : second;
    }

    std::array<TimeRange, 2> breakRanges(const WorkSchedule& record)
    {
        return { TimeRange { .start = record.lunchBreakStart, .end = record.lunchBreakEnd },
                 TimeRange { .start = record.dinnerBreakStart, .end = record.dinnerBreakEnd } };
    }

    int calculateBreakMinutes(const AttendanceRecord& record, const TimeRange& range)
    {
        if (!range.start.isValid() || !range.end.isValid() || range.start >= range.end) {
            return 0;
        }

        int breakMinutes = 0;
        for (const auto& breakRange : breakRanges(record.schedule)) {
            if (!rangesOverlap(range, breakRange)) {
                continue;
            }

            const QTime overlapStart = laterTime(range.start, breakRange.start);
            const QTime overlapEnd = earlierTime(range.end, breakRange.end);
            breakMinutes += overlapStart.secsTo(overlapEnd) / 60;
        }
        return breakMinutes;
    }

    int calculateWorkingMinutes(const AttendanceRecord& record, const TimeRange& range)
    {
        if (!range.start.isValid() || !range.end.isValid() || range.start >= range.end) {
            return 0;
        }

        return range.start.secsTo(range.end) / 60 - calculateBreakMinutes(record, range);
    }
} // namespace

namespace WorkTimeCalculator {
    bool hasValidAttendanceRange(const AttendanceRecord& record)
    {
        return record.arrivalTime.isValid() && record.departureTime.isValid() &&
               record.arrivalTime < record.departureTime;
    }

    ScheduleErrors validateSchedule(const WorkSchedule& schedule)
    {
        const auto invalidRange = [](const QTime& start, const QTime& end) {
            return !start.isValid() || !end.isValid() || start >= end;
        };
        const auto breaks = breakRanges(schedule);
        const bool overlap = rangesOverlap(breaks[0], breaks[1]);
        return { .workRange = invalidRange(schedule.workStartTime, schedule.workEndTime),
                 .lunchRange = invalidRange(breaks[0].start, breaks[0].end) || overlap,
                 .dinnerRange = invalidRange(breaks[1].start, breaks[1].end) || overlap,
                 .mealSubsidyTime = !schedule.mealSubsidyTime.isValid() };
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

        const TimeRange attendanceRange { .start = record.arrivalTime, .end = record.departureTime };
        result.totalBreakMinutes = calculateBreakMinutes(record, attendanceRange);
        result.actualWorkMinutes = attendanceRange.start.secsTo(attendanceRange.end) / 60 - result.totalBreakMinutes;
        if (record.allWorkIsOvertime) {
            result.overtimeMinutes = result.actualWorkMinutes;
            return result;
        }

        // 计算迟到时间
        if (record.arrivalTime > schedule.workStartTime) {
            result.lateMinutes = schedule.workStartTime.secsTo(record.arrivalTime) / 60;
        }

        // 计算早退时间
        if (record.departureTime < schedule.workEndTime) {
            result.earlyLeaveMinutes = record.departureTime.secsTo(schedule.workEndTime) / 60;
        }

        result.standardWorkMinutes =
            calculateWorkingMinutes(record, { .start = schedule.workStartTime, .end = schedule.workEndTime });

        const QTime standardAttendanceStart = laterTime(record.arrivalTime, schedule.workStartTime);
        const QTime standardAttendanceEnd = earlierTime(record.departureTime, schedule.workEndTime);
        const int standardAttendanceMinutes =
            calculateWorkingMinutes(record, { .start = standardAttendanceStart, .end = standardAttendanceEnd });
        result.missingWorkMinutes = result.standardWorkMinutes - standardAttendanceMinutes;

        const QTime earlyOvertimeEnd = earlierTime(record.departureTime, schedule.workStartTime);
        const QTime lateOvertimeStart = laterTime(record.arrivalTime, schedule.workEndTime);
        result.overtimeMinutes =
            calculateWorkingMinutes(record, { .start = record.arrivalTime, .end = earlyOvertimeEnd }) +
            calculateWorkingMinutes(record, { .start = lateOvertimeStart, .end = record.departureTime });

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
