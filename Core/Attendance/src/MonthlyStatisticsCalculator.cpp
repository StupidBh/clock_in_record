#include "Attendance/MonthlyStatisticsCalculator.h"
#include "Attendance/WorkTimeCalculator.h"

std::optional<double> MonthlyStatistics::averageOvertimeMinutes() const
{
    if (workDays == 0) {
        return std::nullopt;
    }
    return static_cast<double>(overtimeMinutes) / workDays;
}

int MonthlyStatistics::targetDifference(int targetMinutesPerDay) const
{
    return overtimeMinutes - targetMinutesPerDay * workDays;
}

namespace MonthlyStatisticsCalculator {
    bool countsMealSubsidy(const AttendanceRecord& record, bool mealSubsidyEnabled)
    {
        return mealSubsidyEnabled && WorkTimeCalculator::hasValidAttendanceRange(record) &&
               record.departureTime >= record.schedule.mealSubsidyTime;
    }

    MonthlyStatistics calculate(const std::span<const AttendanceRecord> records,
                                const bool mealSubsidyEnabled,
                                const bool overtimeOffsetsMissingWork)
    {
        MonthlyStatistics statistics;

        for (const AttendanceRecord& record : records) {
            if (countsMealSubsidy(record, mealSubsidyEnabled)) {
                ++statistics.mealSubsidyCount;
            }

            if (!WorkTimeCalculator::hasValidAttendanceRange(record) ||
                !WorkTimeCalculator::hasValidSchedule(record.schedule)) {
                continue;
            }

            const WorkTimeResult result = WorkTimeCalculator::calculateWorkTimeResult(record);
            if (record.needAverageCal) {
                ++statistics.workDays;
            }
            statistics.overtimeMinutes += result.overtimeMinutes;
            statistics.missingWorkMinutes += result.missingWorkMinutes;
        }

        WorkTimeResult totals;
        totals.overtimeMinutes = statistics.overtimeMinutes;
        totals.missingWorkMinutes = statistics.missingWorkMinutes;
        totals = WorkTimeCalculator::applyOvertimeOffset(totals, overtimeOffsetsMissingWork);
        statistics.overtimeMinutes = totals.overtimeMinutes;
        statistics.missingWorkMinutes = totals.missingWorkMinutes;

        return statistics;
    }
} // namespace MonthlyStatisticsCalculator
