#pragma once
#include "Attendance/AttendanceStatistics.h"

#include <QString>
#include <QStringList>

namespace AttendanceFormatter {
    [[nodiscard]] QString formatMinutes(int minutes);
    [[nodiscard]] QStringList dayDetails(const DayDetails& details);
    [[nodiscard]] QString dayTypeName(DayType type);
    [[nodiscard]] QString departureText(const AttendanceRecord& record);
    [[nodiscard]] QString forecastTime(std::optional<int> minutes);
    [[nodiscard]] QStringList forecastGuidance(const AttendanceRecord& shift,
                                               const DepartureForecast& forecast,
                                               MonthlyRules rules,
                                               bool incompleteMonth);
    [[nodiscard]] QString formatDailyResult(const WorkTimeResult& result);
}
