#include "Attendance/WorkTimeCalculator.h"
#include "TestSupport.h"

using namespace TestSupport;

namespace {
    void testDefaultSchedule()
    {
        AttendanceRecord record;
        const WorkTimeResult result = WorkTimeCalculator::calculateWorkTimeResult(record);

        expectEqual("default actual work", result.actualWorkMinutes, 480);
        expectEqual("default standard work", result.standardWorkMinutes, 480);
        expectEqual("default breaks", result.totalBreakMinutes, 60);
        expectEqual("default overtime", result.overtimeMinutes, 0);
        expectEqual("default missing work", result.missingWorkMinutes, 0);
    }

    void testEarlyAndLateOvertime()
    {
        AttendanceRecord record;
        record.arrivalTime = QTime(8, 0);
        record.departureTime = QTime(19, 0);

        const WorkTimeResult result = WorkTimeCalculator::calculateWorkTimeResult(record);
        expectEqual("early and late overtime", result.overtimeMinutes, 90);
        expectEqual("early and late missing work", result.missingWorkMinutes, 0);
        expectEqual("early and late breaks", result.totalBreakMinutes, 90);
    }

    void testMissingWorkAndOvertimeRemainSeparate()
    {
        AttendanceRecord record;
        record.arrivalTime = QTime(10, 0);
        record.departureTime = QTime(19, 0);

        const WorkTimeResult result = WorkTimeCalculator::calculateWorkTimeResult(record);
        expectEqual("separate overtime", result.overtimeMinutes, 30);
        expectEqual("separate missing work", result.missingWorkMinutes, 60);

        const WorkTimeResult unchanged = WorkTimeCalculator::applyOvertimeOffset(result, false);
        expectEqual("disabled offset overtime", unchanged.overtimeMinutes, 30);
        expectEqual("disabled offset missing work", unchanged.missingWorkMinutes, 60);

        const WorkTimeResult offset = WorkTimeCalculator::applyOvertimeOffset(result, true);
        expectEqual("enabled offset overtime", offset.overtimeMinutes, 0);
        expectEqual("enabled offset missing work", offset.missingWorkMinutes, 30);

        record.departureTime = QTime(20, 0);
        const WorkTimeResult overtimeRemains =
            WorkTimeCalculator::applyOvertimeOffset(WorkTimeCalculator::calculateWorkTimeResult(record), true);
        expectEqual("enabled offset remaining overtime", overtimeRemains.overtimeMinutes, 30);
        expectEqual("enabled offset no missing work", overtimeRemains.missingWorkMinutes, 0);

        record.departureTime = QTime(23, 0);
        const WorkTimeResult largeOvertime = WorkTimeCalculator::calculateWorkTimeResult(record);
        expectEqual("large overtime before offset", largeOvertime.overtimeMinutes, 270);
        expectEqual("missing work before large offset", largeOvertime.missingWorkMinutes, 60);

        const WorkTimeResult largeOvertimeRemains = WorkTimeCalculator::applyOvertimeOffset(largeOvertime, true);
        expectEqual("large overtime after offset", largeOvertimeRemains.overtimeMinutes, 210);
        expectEqual("missing work after large offset", largeOvertimeRemains.missingWorkMinutes, 0);
    }

    void testLateArrivalAndEarlyDeparture()
    {
        AttendanceRecord record;
        record.arrivalTime = QTime(10, 0);
        record.departureTime = QTime(17, 0);

        const WorkTimeResult result = WorkTimeCalculator::calculateWorkTimeResult(record);
        expectEqual("late arrival", result.lateMinutes, 60);
        expectEqual("early departure", result.earlyLeaveMinutes, 60);
        expectEqual("late and early overtime", result.overtimeMinutes, 0);
        expectEqual("late and early missing work", result.missingWorkMinutes, 120);
    }

    void testBreakOverlapAcrossWorkEnd()
    {
        AttendanceRecord record;
        record.arrivalTime = QTime(8, 30);
        record.departureTime = QTime(19, 0);
        record.schedule.dinnerBreakStart = QTime(17, 30);
        record.schedule.dinnerBreakEnd = QTime(18, 30);

        const WorkTimeResult result = WorkTimeCalculator::calculateWorkTimeResult(record);
        expectEqual("crossing break standard work", result.standardWorkMinutes, 450);
        expectEqual("crossing break overtime", result.overtimeMinutes, 60);
        expectEqual("crossing break missing work", result.missingWorkMinutes, 0);
    }

    void testInvalidRanges()
    {
        AttendanceRecord invalidAttendance;
        invalidAttendance.departureTime = invalidAttendance.arrivalTime;
        expectFalse("equal attendance range", WorkTimeCalculator::hasValidAttendanceRange(invalidAttendance));

        const WorkTimeResult empty = WorkTimeCalculator::calculateWorkTimeResult(invalidAttendance);
        expectEqual("invalid attendance actual work", empty.actualWorkMinutes, 0);
        expectEqual("invalid attendance overtime", empty.overtimeMinutes, 0);
        expectEqual("invalid attendance missing work", empty.missingWorkMinutes, 0);

        AttendanceRecord overlappingBreaks;
        overlappingBreaks.schedule.dinnerBreakStart = QTime(13, 0);
        overlappingBreaks.schedule.dinnerBreakEnd = QTime(14, 0);
        expectFalse("overlapping breaks", WorkTimeCalculator::hasValidSchedule(overlappingBreaks.schedule));
        const auto overlap = WorkTimeCalculator::validateSchedule(overlappingBreaks.schedule);
        expectTrue("overlap marks only both breaks",
                   overlap.lunchRange && overlap.dinnerRange && !overlap.workRange && !overlap.mealSubsidyTime);
        WorkSchedule schedule;
        schedule.workEndTime = schedule.workStartTime;
        schedule.mealSubsidyTime = QTime();
        const auto independent = WorkTimeCalculator::validateSchedule(schedule);
        expectTrue("independent work and threshold errors",
                   independent.workRange && independent.mealSubsidyTime && !independent.lunchRange &&
                       !independent.dinnerRange);

        AttendanceRecord valid;
        expectTrue("default attendance range", WorkTimeCalculator::hasValidAttendanceRange(valid));
        expectTrue("default schedule", WorkTimeCalculator::hasValidSchedule(valid.schedule));
    }

    void testAllWorkIsOvertime()
    {
        AttendanceRecord record;
        record.arrivalTime = QTime(10, 0);
        record.departureTime = QTime(16, 0);
        record.allWorkIsOvertime = true;
        const auto result = WorkTimeCalculator::calculateWorkTimeResult(record);
        expectEqual("weekend break", result.totalBreakMinutes, 60);
        expectEqual("weekend actual", result.actualWorkMinutes, 300);
        expectEqual("weekend overtime", result.overtimeMinutes, 300);
        expectEqual("weekend standard", result.standardWorkMinutes, 0);
        expectEqual("weekend missing", result.missingWorkMinutes, 0);
        expectEqual("weekend late", result.lateMinutes, 0);
        expectEqual("weekend early leave", result.earlyLeaveMinutes, 0);
    }

    void testSplitShiftAndLeave()
    {
        AttendanceRecord day;
        day.details.gaps = { { 720, 840 } };
        day.state = RecordState::Pending;
        day.departureTime = { };
        expectEqual("earlier work at return", WorkTimeCalculator::workedUntil(day, 840), 180);
        expectEqual("first minute after return", WorkTimeCalculator::workedUntil(day, 841), 181);

        day.state = RecordState::Complete;
        day.departureTime = QTime(18, 0);
        day.details.leave = { { 690, 870 } };
        const auto work = WorkTimeCalculator::calculateWorkTimeResult(day);
        expectEqual("lunch excluded from leave", work.leaveMinutes, 120);
        expectEqual("leave reduces required work", work.standardWorkMinutes, 360);
        expectEqual("gaps, breaks and leave deducted once", work.actualWorkMinutes, 360);
        expectEqual("no uncovered work", work.missingWorkMinutes, 0);

        day.arrivalTime = QTime(13, 30);
        day.details = { .leave = { { 540, 750 } } };
        expectEqual("lunch after leave is not late", WorkTimeCalculator::calculateWorkTimeResult(day).lateMinutes, 0);
        day.arrivalTime = QTime(9, 0);
        day.departureTime = QTime(12, 30);
        day.details.leave = { { 810, 1080 } };
        expectEqual("lunch before leave is not early",
                    WorkTimeCalculator::calculateWorkTimeResult(day).earlyLeaveMinutes,
                    0);
    }

    void testOvernightAndInvariants()
    {
        AttendanceRecord record;
        record.departureTime = QTime(1, 0);
        record.nextDay = true;
        const auto night = WorkTimeCalculator::calculateWorkTimeResult(record);
        expectEqual("night actual", night.actualWorkMinutes, 870);
        expectEqual("night overtime", night.overtimeMinutes, 390);
        record.arrivalTime = QTime(14, 0);
        record.departureTime = QTime(13, 0);
        expectEqual("following lunch partially overlaps",
                    WorkTimeCalculator::calculateWorkTimeResult(record).totalBreakMinutes,
                    60);
        record.departureTime = QTime(14, 1);
        expectFalse("over 24h", WorkTimeCalculator::hasValidAttendanceRange(record));
        for (int start = 0; start < 1440; start += 17) {
            record.arrivalTime = QTime(0, 0).addSecs(start * 60);
            for (int duration = 1; duration <= 1440; duration += 13) {
                record.nextDay = start + duration >= 1440;
                record.departureTime = record.arrivalTime.addSecs(duration * 60);
                for (bool all : { false, true }) {
                    record.allWorkIsOvertime = all;
                    const auto raw = WorkTimeCalculator::calculateWorkTimeResult(record);
                    const auto net = WorkTimeCalculator::applyOvertimeOffset(raw, true);
                    expectEqual("elapsed conserved", raw.actualWorkMinutes + raw.totalBreakMinutes, duration);
                    expectEqual("work conserved",
                                raw.actualWorkMinutes,
                                raw.standardWorkMinutes - raw.missingWorkMinutes + raw.overtimeMinutes);
                    expectEqual("offset balance",
                                raw.overtimeMinutes - raw.missingWorkMinutes,
                                net.overtimeMinutes - net.missingWorkMinutes);
                }
            }
        }
    }
} // namespace

int main()
{
    testDefaultSchedule();
    testSplitShiftAndLeave();
    testOvernightAndInvariants();
    testEarlyAndLateOvertime();
    testMissingWorkAndOvertimeRemainSeparate();
    testLateArrivalAndEarlyDeparture();
    testBreakOverlapAcrossWorkEnd();
    testInvalidRanges();
    testAllWorkIsOvertime();
    return failures == 0 ? 0 : 1;
}
