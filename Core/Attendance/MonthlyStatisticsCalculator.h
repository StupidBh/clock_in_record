#pragma once
#include "Attendance/AttendanceTypes.h"

#include <span>
#include <optional>

struct MonthlyStatistics
{
    int workDays = 0;
    int overtimeMinutes = 0;
    int missingWorkMinutes = 0;
    int mealSubsidyCount = 0;

    [[nodiscard]] std::optional<double> averageOvertimeMinutes() const;
    [[nodiscard]] int targetDifference(int targetMinutesPerDay) const;
};

namespace MonthlyStatisticsCalculator {
    [[nodiscard]] bool countsMealSubsidy(const AttendanceRecord& record, bool mealSubsidyEnabled);
    [[nodiscard]] MonthlyStatistics
        calculate(std::span<const AttendanceRecord> records, bool mealSubsidyEnabled, bool overtimeOffsetsMissingWork);
}
