#include "Attendance/AttendanceStatistics.h"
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
                         .countsMeal = AttendanceStatistics::countsMealSubsidy(record, mealEnabled) };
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
        int lo = (day.details.gaps.isEmpty() ? arrival : day.details.gaps.last().end) + 1;
        int hi = arrival + 1441;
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

namespace AttendanceStatistics {
    bool countsMealSubsidy(const AttendanceRecord& record, bool mealSubsidyEnabled)
    {
        return mealSubsidyEnabled && WorkTimeCalculator::hasValidAttendanceRange(record) &&
               (record.nextDay || record.departureTime >= record.schedule.mealSubsidyTime);
    }

    QList<ShiftOverlap> shiftOverlaps(const QMap<QDate, AttendanceRecord>& records, const QSet<QDate>& changedDates)
    {
        QList<ShiftOverlap> result;
        for (const auto& [date, first] : records.asKeyValueRange()) {
            if ((!first.nextDay && first.state != RecordState::Pending) ||
                !AttendanceRecords::validRecord(date, first)) {
                continue;
            }
            const auto next = date.addDays(1);
            if (!changedDates.contains(date) && !changedDates.contains(next)) {
                continue;
            }
            const auto second = records.constFind(next);
            if (second == records.cend() || second->state == RecordState::Marker ||
                !AttendanceRecords::validRecord(next, *second)) {
                continue;
            }
            const auto spans = AttendanceRecords::punchIntervals(*second);
            auto prior = AttendanceRecords::punchIntervals(first);
            // No end can be inferred for the open tail, but all earlier segments have real departures.
            if (first.state == RecordState::Pending) {
                prior.removeLast();
            }
            for (const auto& a : std::as_const(prior)) {
                for (const auto& b : spans) {
                    const int start = qMax(a.start - 1440, b.start);
                    const int end = qMin(a.end - 1440, b.end);
                    if (start < end) {
                        const bool pending = second->state == RecordState::Pending && b == spans.last();
                        result.append(
                            { next, QTime(0, 0).addSecs(start * 60), QTime(0, 0).addSecs(end * 60), pending });
                    }
                }
            }
        }
        return result;
    }

    DepartureForecast forecast(AttendanceRecord day, const MonthlyStatistics& otherDays, MonthlyRules rules)
    {
        DepartureForecast result;
        result.targetDays = otherDays.workDays + (day.needAverageCal ? 1 : 0);
        if (!day.arrivalTime.isValid() || day.state == RecordState::Marker || day.dayType == DayType::Leave ||
            !WorkTimeCalculator::hasValidSchedule(day.schedule)) {
            return result;
        }
        if (result.targetDays && WorkTimeCalculator::hasValidAttendanceRange(day)) {
            const auto projected =
                combined(otherDays, WorkTimeCalculator::calculateWorkTimeResult(day), rules.offsetEnabled);
            result.projectedAverage = static_cast<double>(projected.overtimeMinutes) / result.targetDays;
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
            if (result.targetDays) {
                result.monthlyTarget = earliestDeparture(day, [&](const WorkTimeResult& work) {
                    return work.actualWorkMinutes >= work.standardWorkMinutes &&
                           combined(otherDays, work, rules.offsetEnabled).overtimeMinutes >= result.targetDays * target;
                });
            }
        }
        return result;
    }

    MonthPlan planMonth(const MonthlyReport& report, QDate first, const WorkSchedule& schedule, const ShiftCycle& cycle)
    {
        MonthPlan plan;
        QMap<QDate, AttendanceRecord> shifts;
        const auto last = report.month.addDays(report.month.daysInMonth() - 1);
        for (auto date = qMax(first, report.month); date.isValid() && date <= last; date = date.addDays(1)) {
            const auto day = report.days.constFind(date);
            if (day != report.days.cend() && (!*day || (*day)->record.state == RecordState::Complete)) {
                continue;
            }
            auto shift = AttendanceRecords::planned(date,
                                                    schedule,
                                                    cycle,
                                                    day == report.days.cend() ? nullptr : &(*day)->record);
            if (shift.state == RecordState::Marker) {
                shift.arrivalTime = shift.schedule.workStartTime;
            }
            if (isWorkday(date, shift.dayType) && shift.needAverageCal) {
                shifts.insert(date, shift);
            }
        }
        const int remaining = static_cast<int>(shifts.size());
        const auto& totals = report.totals;
        plan.targetMinutes = report.rules.targetMinutesPerDay * (totals.workDays + remaining);
        const bool offset = report.rules.offsetEnabled;
        const int deficit = offset && plan.targetMinutes ? totals.missingWorkMinutes : 0;
        plan.neededMinutes = qMax(0, plan.targetMinutes - totals.overtimeMinutes + deficit);
        if (remaining) {
            plan.perDay = (plan.neededMinutes + remaining - 1) / remaining;
        }
        for (const auto& [date, shift] : shifts.asKeyValueRange()) {
            const auto departure = earliestDeparture(shift, [&](const WorkTimeResult& work) {
                const int net = work.overtimeMinutes - (offset ? work.missingWorkMinutes : 0);
                return net >= plan.perDay && work.actualWorkMinutes >= work.standardWorkMinutes;
            });
            plan.departures.insert(date, departure);
        }
        return plan;
    }

    std::optional<DepartureScenario> simulate(const MonthlyReport& report,
                                              QDate date,
                                              const WorkSchedule& schedule,
                                              int departure,
                                              const ShiftCycle& cycle)
    {
        if (!date.isValid() || QDate(date.year(), date.month(), 1) != report.month || departure < 0 ||
            departure >= 2880) {
            return std::nullopt;
        }
        auto shift = AttendanceRecords::planned(date, schedule, cycle);
        MonthlyStatistics totals;
        for (const auto& [key, day] : report.days.asKeyValueRange()) {
            if (key == date) {
                if (!day || day->record.dayType == DayType::Leave) {
                    return std::nullopt;
                }
                shift = AttendanceRecords::planned(date, schedule, cycle, &day->record);
                if (shift.state == RecordState::Marker) {
                    shift.arrivalTime = shift.schedule.workStartTime;
                }
            }
            else if (day) {
                summarizeDay(day->record, report.rules.mealEnabled, totals);
            }
        }
        shift.state = RecordState::Complete;
        shift.departureTime = QTime(0, 0).addSecs(departure * 60);
        shift.nextDay = departure >= 1440;
        if (!AttendanceRecords::validRecord(date, shift)) {
            return std::nullopt;
        }
        const auto day = summarizeDay(shift, report.rules.mealEnabled, totals);
        finishMonth(totals, report.rules.offsetEnabled);
        return DepartureScenario { day, totals };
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

    MonthlyReport buildMonthlyReport(const QDate& month,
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
                ++report.totals.unreadableDays;
            }
            else if (const auto it = visibleRecords.constFind(date); it != visibleRecords.cend()) {
                report.days.insert(date, summarizeDay(it.value(), rules.mealEnabled, report.totals));
            }
        }
        finishMonth(report.totals, rules.offsetEnabled);
        return report;
    }

    MonthlyStatistics sumMonths(std::span<const MonthlyStatistics> months)
    {
        // Offset is settled inside each monthly report, never across months.
        MonthlyStatistics total;
        for (const auto& stats : months) {
            total.unreadableDays += stats.unreadableDays;
            total.pendingDays += stats.pendingDays;
            total.workDays += stats.workDays;
            total.attendanceDays += stats.attendanceDays;
            total.actualWorkMinutes += stats.actualWorkMinutes;
            total.overtimeMinutes += stats.overtimeMinutes;
            total.offsetMinutes += stats.offsetMinutes;
            total.missingWorkMinutes += stats.missingWorkMinutes;
            total.mealSubsidyCount += stats.mealSubsidyCount;
        }
        return total;
    }

    AnnualStatistics buildAnnualReport(int year,
                                       const QMap<QDate, AttendanceRecord>& records,
                                       const QSet<QDate>& corruptDates,
                                       MonthlyRules rules)
    {
        AnnualStatistics result;
        for (int month = 1; month <= 12; ++month) {
            const auto report = buildMonthlyReport(QDate(year, month, 1), records, corruptDates, rules);
            const auto& stats = report.totals;
            result.months[month - 1] = stats;
            result.peakWork = qMax(result.peakWork, stats.actualWorkMinutes);
            result.peakOvertime = qMax(result.peakOvertime, stats.overtimeMinutes);
        }
        result.totals = sumMonths(result.months);
        result.unreadableDays = result.totals.unreadableDays;
        return result;
    }
} // namespace AttendanceStatistics
