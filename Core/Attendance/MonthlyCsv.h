#pragma once
#include "Attendance/AttendanceTypes.h"

#include <QByteArray>
#include <QDate>
#include <QMap>
#include <QSet>

struct MonthlyReport;
struct AnnualStatistics;
struct MonthlyRules;

namespace MonthlyCsv {
    [[nodiscard]] QByteArray render(const QDate& month,
                                    const QMap<QDate, AttendanceRecord>& visibleRecords,
                                    const QSet<QDate>& corruptDates,
                                    bool mealEnabled,
                                    bool offsetEnabled,
                                    int targetMinutesPerDay);
    enum class DetailMode
    {
        Full,
        Redacted
    };
    [[nodiscard]] QByteArray render(const MonthlyReport& report, DetailMode mode = DetailMode::Full);
    [[nodiscard]] QByteArray renderAnnual(int year, const AnnualStatistics& report, MonthlyRules rules);
}
