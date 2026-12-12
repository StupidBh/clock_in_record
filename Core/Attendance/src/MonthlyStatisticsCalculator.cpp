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

namespace {
    MonthlyDay summarizeDay(const AttendanceRecord& record, bool mealEnabled, MonthlyStatistics& totals)
    {
        MonthlyDay day { .record = record,
                         .rawWork = WorkTimeCalculator::calculateWorkTimeResult(record),
                         .countsMeal = MonthlyStatisticsCalculator::countsMealSubsidy(record, mealEnabled) };
        if (day.countsMeal) {
            ++totals.mealSubsidyCount;
        }
        if (record.state == RecordState::Pending) {
            ++totals.pendingDays;
        }
        if (WorkTimeCalculator::hasValidAttendanceRange(record) &&
            WorkTimeCalculator::hasValidSchedule(record.schedule)) {
            ++totals.attendanceDays;
            totals.actualWorkMinutes += day.rawWork.actualWorkMinutes;
            if (record.needAverageCal) {
                ++totals.workDays;
            }
            totals.overtimeMinutes += day.rawWork.overtimeMinutes;
            totals.missingWorkMinutes += day.rawWork.missingWorkMinutes;
        }
        return day;
    }

    WorkTimeResult combined(const MonthlyStatistics& totals, const WorkTimeResult& day, bool offsetEnabled)
    {
        return WorkTimeCalculator::applyOvertimeOffset(
            { .overtimeMinutes = totals.overtimeMinutes + day.overtimeMinutes,
              .missingWorkMinutes = totals.missingWorkMinutes + day.missingWorkMinutes },
            offsetEnabled);
    }

    void finishMonth(MonthlyStatistics& totals, bool offsetEnabled)
    {
        const auto adjusted = combined(totals, { }, offsetEnabled);
        totals.offsetMinutes = totals.overtimeMinutes - adjusted.overtimeMinutes;
        totals.overtimeMinutes = adjusted.overtimeMinutes;
        totals.missingWorkMinutes = adjusted.missingWorkMinutes;
    }
} // namespace

namespace MonthlyStatisticsCalculator {
    bool countsMealSubsidy(const AttendanceRecord& record, bool mealSubsidyEnabled)
    {
        return mealSubsidyEnabled && WorkTimeCalculator::hasValidAttendanceRange(record) &&
               (record.nextDay || record.departureTime >= record.schedule.mealSubsidyTime);
    }

    MonthlyStatistics
        calculate(std::span<const AttendanceRecord> records, bool mealSubsidyEnabled, bool overtimeOffsetsMissingWork)
    {
        MonthlyStatistics totals;
        for (const AttendanceRecord& record : records) {
            summarizeDay(record, mealSubsidyEnabled, totals);
        }
        finishMonth(totals, overtimeOffsetsMissingWork);
        return totals;
    }

    MonthlyReport buildReport(const QDate& month,
                              const QMap<QDate, AttendanceRecord>& visibleRecords,
                              const QSet<QDate>& corruptDates,
                              MonthlyRules rules)
    {
        MonthlyReport report;
        report.rules = rules;
        if (!month.isValid()) {
            return report;
        }
        report.month = QDate(month.year(), month.month(), 1);
        for (int day = 1; day <= month.daysInMonth(); ++day) {
            const QDate date(month.year(), month.month(), day);
            if (corruptDates.contains(date)) {
                report.days.insert(date, std::nullopt);
            }
            else if (const auto it = visibleRecords.constFind(date); it != visibleRecords.cend()) {
                report.days.insert(date, summarizeDay(it.value(), rules.mealEnabled, report.totals));
            }
        }
        finishMonth(report.totals, rules.offsetEnabled);
        return report;
    }
} // namespace MonthlyStatisticsCalculator
