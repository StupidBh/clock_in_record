#pragma once
#include <QByteArray>

struct MonthlyReport;
struct AnnualStatistics;
struct MonthlyRules;

namespace MonthlyCsv {
    enum class DetailMode
    {
        Full,
        Redacted
    };
    [[nodiscard]] QByteArray render(const MonthlyReport& report, DetailMode mode);
    [[nodiscard]] QByteArray renderAnnual(int year, const AnnualStatistics& report, MonthlyRules rules);
}
