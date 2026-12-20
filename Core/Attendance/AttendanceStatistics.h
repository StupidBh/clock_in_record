#pragma once
#include "Attendance/AttendanceTypes.h"

#include <QDate>
#include <QList>
#include <QMap>
#include <QSet>

#include <array>
#include <optional>
#include <span>

struct MonthlyReview
{
    QMap<QDate, QStringList> issues;
    int missingDays = 0;
};

struct MonthlyStatistics
{
    int workDays = 0;
    int overtimeMinutes = 0;
    int missingWorkMinutes = 0;
    int mealSubsidyCount = 0;
    int attendanceDays = 0;
    int actualWorkMinutes = 0;
    int offsetMinutes = 0;
    int pendingDays = 0;
    int unreadableDays = 0;

    [[nodiscard]] std::optional<double> averageOvertimeMinutes() const;
    [[nodiscard]] int targetDifference(int targetMinutesPerDay) const;
};

struct MonthlyRules
{
    bool mealEnabled = false;
    bool offsetEnabled = false;
    int targetMinutesPerDay = 0;
};

struct MonthlyDay
{
    AttendanceRecord record;
    WorkTimeResult rawWork;
    bool countsMeal = false;
};

struct MonthlyReport
{
    QDate month;
    MonthlyRules rules;
    // A present date with no value represents an unreadable record.
    QMap<QDate, std::optional<MonthlyDay>> days;
    MonthlyStatistics totals;
};

struct AnnualStatistics
{
    std::array<MonthlyStatistics, 12> months;
    MonthlyStatistics totals;
    int peakWork = 0;
    int peakOvertime = 0;
};

struct DepartureForecast
{
    // Minutes from midnight on the arrival date, including the following day.
    std::optional<int> standard;
    std::optional<int> dailyTarget;
    std::optional<int> monthlyTarget;
    std::optional<double> projectedAverage;
    int targetDays = 0;
};

struct MonthPlan
{
    int targetMinutes = 0;
    int neededMinutes = 0;
    int perDay = 0;
    QMap<QDate, std::optional<int>> departures;
};

struct DepartureScenario
{
    MonthlyDay day;
    MonthlyStatistics totals;
};

struct ShiftOverlap
{
    QDate date; // Date of the second arrival.
    QTime start;
    QTime end;  // Upper bound only while the second shift is pending.
    bool pending = false;
};

namespace AttendanceStatistics {
    [[nodiscard]] bool countsMealSubsidy(const AttendanceRecord& record, bool mealSubsidyEnabled);
    [[nodiscard]] QList<ShiftOverlap> shiftOverlaps(const QMap<QDate, AttendanceRecord>& records,
                                                    const QSet<QDate>& changedDates);
    // Include both neighboring dates in data to detect shifts across month boundaries.
    [[nodiscard]] MonthlyReview
        reviewMonth(const RecordRange& data, QDate first, QDate today, const ShiftCycle& cycle = { });
    [[nodiscard]] DepartureForecast
        forecast(const AttendanceRecord& day, const MonthlyStatistics& otherDays, MonthlyRules rules);
    [[nodiscard]] MonthPlan planMonth(const MonthlyReport& report,
                                      QDate first,
                                      const WorkSchedule& schedule,
                                      const ShiftCycle& cycle = { });
    [[nodiscard]] std::optional<DepartureScenario> simulate(const MonthlyReport& report,
                                                            QDate date,
                                                            const WorkSchedule& schedule,
                                                            int departure,
                                                            const ShiftCycle& cycle = { });
    [[nodiscard]] MonthlyReport buildMonthlyReport(QDate month, const RecordRange& data, MonthlyRules rules);
    [[nodiscard]] MonthlyStatistics sumMonths(std::span<const MonthlyStatistics> months);
    [[nodiscard]] AnnualStatistics buildAnnualReport(int year, const RecordRange& data, MonthlyRules rules);
} // namespace AttendanceStatistics
