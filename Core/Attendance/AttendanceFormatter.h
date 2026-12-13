#pragma once
#include "Attendance/AttendanceTypes.h"
#include "Attendance/MonthlyStatisticsCalculator.h"

#include <QDate>
#include <QString>
#include <QStringList>

namespace AttendanceFormatter {
    [[nodiscard]] QString formatMinutes(int minutes);
    [[nodiscard]] QString dayTypeName(DayType type);
    [[nodiscard]] QString departureText(const AttendanceRecord& record);
    [[nodiscard]] QString forecastTime(std::optional<int> minutes);
    [[nodiscard]] QStringList forecastGuidance(const AttendanceRecord& shift,
                                               const MonthlyStatistics& otherDays,
                                               MonthlyRules rules,
                                               bool incompleteMonth);
    [[nodiscard]] QString formatDailyResult(const WorkTimeResult& result);
    [[nodiscard]] QString formatMonthlySummary(const QDate& month,
                                               const MonthlyStatistics& statistics,
                                               int targetMinutesPerDay,
                                               bool mealSubsidyEnabled);
}
