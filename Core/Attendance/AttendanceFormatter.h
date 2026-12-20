#pragma once
#include "Attendance/AttendanceTypes.h"
#include "Attendance/AttendanceStatistics.h"

#include <QDate>
#include <QString>
#include <QStringList>

namespace AttendanceFormatter {
    [[nodiscard]] QString formatMinutes(int minutes);
    [[nodiscard]] QString ranges(const QList<MinuteRange>& intervals);
    [[nodiscard]] QStringList dayDetails(const DayDetails& details);
    [[nodiscard]] QString dayTypeName(DayType type);
    [[nodiscard]] QString departureText(const AttendanceRecord& record);
    [[nodiscard]] QString forecastTime(std::optional<int> minutes);
    [[nodiscard]] QStringList forecastGuidance(const AttendanceRecord& shift,
                                               const DepartureForecast& forecast,
                                               MonthlyRules rules,
                                               bool incompleteMonth);
    [[nodiscard]] QString formatDailyResult(const WorkTimeResult& result);
    [[nodiscard]] QString formatMonthlySummary(const QDate& month,
                                               const MonthlyStatistics& statistics,
                                               int targetMinutesPerDay,
                                               bool mealSubsidyEnabled);
}
