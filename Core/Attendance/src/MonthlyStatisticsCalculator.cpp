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

    // Work and net overtime never decrease as departure advances, even during a break.
    template<typename Predicate>
    std::optional<int> earliestDeparture(AttendanceRecord day, Predicate reached)
    {
        const int arrival = day.arrivalTime.msecsSinceStartOfDay() / 60000;
        day.state = RecordState::Complete;
        int lo = arrival + 1, hi = arrival + 1441;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            day.nextDay = mid >= 1440;
            day.departureTime = QTime(0, 0).addSecs(mid * 60);
            if (reached(WorkTimeCalculator::calculateWorkTimeResult(day))) {
                hi = mid;
            }
            else {
                lo = mid + 1;
            }
        }
        if (lo > arrival + 1440) {
            return std::nullopt;
        }
        return lo;
    }
} // namespace

namespace MonthlyStatisticsCalculator {
    bool countsMealSubsidy(const AttendanceRecord& record, bool mealSubsidyEnabled)
    {
        return mealSubsidyEnabled && WorkTimeCalculator::hasValidAttendanceRange(record) &&
               (record.nextDay || record.departureTime >= record.schedule.mealSubsidyTime);
    }

    DepartureForecast forecast(AttendanceRecord day, const MonthlyStatistics& otherDays, MonthlyRules rules)
    {
        DepartureForecast result;
        if (!day.arrivalTime.isValid() || day.state == RecordState::Marker || day.dayType == DayType::Leave ||
            !WorkTimeCalculator::hasValidSchedule(day.schedule)) {
            return result;
        }
        const int days = otherDays.workDays + (day.needAverageCal ? 1 : 0);
        if (days && WorkTimeCalculator::hasValidAttendanceRange(day)) {
            const auto projected =
                combined(otherDays, WorkTimeCalculator::calculateWorkTimeResult(day), rules.offsetEnabled);
            result.projectedAverage = static_cast<double>(projected.overtimeMinutes) / days;
        }
        if (!day.allWorkIsOvertime) {
            result.standard = earliestDeparture(day, [](const WorkTimeResult& work) {
                return work.actualWorkMinutes >= work.standardWorkMinutes;
            });
        }
        const int target = rules.targetMinutesPerDay;
        if (target > 0) {
            result.dailyTarget = earliestDeparture(day, [&](const WorkTimeResult& work) {
                return WorkTimeCalculator::applyOvertimeOffset(work, rules.offsetEnabled).overtimeMinutes >= target;
            });
            if (days) {
                result.monthlyTarget = earliestDeparture(day, [&](const WorkTimeResult& work) {
                    return work.actualWorkMinutes >= work.standardWorkMinutes &&
                           combined(otherDays, work, rules.offsetEnabled).overtimeMinutes >= days * target;
                });
            }
        }
        return result;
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
