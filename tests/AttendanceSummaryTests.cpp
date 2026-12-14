#include "Attendance/AttendanceFormatter.h"
#include "Attendance/MonthlyCsv.h"
#include "Attendance/AttendanceStatistics.h"
#include "Attendance/WorkTimeCalculator.h"

#include <QString>

#include <array>
#include <iostream>

namespace {
    int failures = 0;

    void expectEqual(const char* name, const int actual, const int expected)
    {
        if (actual == expected) {
            return;
        }

        std::cerr << name << ": expected " << expected << ", got " << actual << '\n';
        ++failures;
    }

    void expectEqual(const char* name, const QString& actual, const QString& expected)
    {
        if (actual == expected) {
            return;
        }

        std::cerr << name << ": expected \"" << expected.toStdString() << "\", got \"" << actual.toStdString()
                  << "\"\n";
        ++failures;
    }

    void testMonthlyCalculation()
    {
        AttendanceRecord missingWork;
        missingWork.arrivalTime = QTime(10, 0);

        AttendanceRecord overtime;
        overtime.departureTime = QTime(23, 0);

        AttendanceRecord excludedFromAverage;
        excludedFromAverage.needAverageCal = false;
        excludedFromAverage.departureTime = QTime(19, 0);

        AttendanceRecord invalidSchedule;
        invalidSchedule.departureTime = QTime(22, 0);
        invalidSchedule.schedule.workEndTime = invalidSchedule.schedule.workStartTime;

        const std::array records { missingWork, overtime, excludedFromAverage, invalidSchedule };
        const MonthlyStatistics statistics = AttendanceStatistics::calculate(records, true, true);

        expectEqual("monthly work days", statistics.workDays, 2);
        expectEqual("monthly offset overtime", statistics.overtimeMinutes, 240);
        expectEqual("monthly offset missing work", statistics.missingWorkMinutes, 0);
        expectEqual("monthly meal subsidies", statistics.mealSubsidyCount, 2);
    }

    void testWeekendReport()
    {
        using namespace Qt::StringLiterals;
        const QDate date(2026, 6, 7);
        AttendanceRecord weekend;
        weekend.departureTime = QTime(21, 0);
        for (const bool included : { false, true }) {
            weekend.needAverageCal = included;
            for (const bool allOvertime : { false, true }) {
                weekend.allWorkIsOvertime = allOvertime;
                const auto report =
                    AttendanceStatistics::buildMonthlyReport(date, { { date, weekend } }, { }, { true, true, 95 });
                expectEqual("weekend target day independent", report.totals.workDays, included ? 1 : 0);
                expectEqual("weekend at subsidy threshold", report.totals.mealSubsidyCount, 1);
                expectEqual("weekend monthly overtime", report.totals.overtimeMinutes, allOvertime ? 630 : 150);
                if (allOvertime) {
                    expectEqual(
                        "weekend raw overtime in CSV",
                        QString::fromUtf8(MonthlyCsv::render(report)).contains(u"2026-06-07,09:00,21:00,630,630,0,"),
                        true);
                }
            }
        }
        expectEqual("weekend meal disabled", AttendanceStatistics::countsMealSubsidy(weekend, false), false);
        weekend.departureTime = QTime(20, 59);
        expectEqual("weekend below threshold", AttendanceStatistics::countsMealSubsidy(weekend, true), false);
    }

    void testFormatting()
    {
        using namespace Qt::StringLiterals;

        expectEqual("positive minutes", AttendanceFormatter::formatMinutes(90), u"1小时30分钟"_s);
        expectEqual("negative minutes", AttendanceFormatter::formatMinutes(-90), u"-1小时30分钟"_s);
        expectEqual("zero minutes", AttendanceFormatter::formatMinutes(0), u"0分钟"_s);
        expectEqual("whole hours", AttendanceFormatter::formatMinutes(120), u"2小时"_s);

        const WorkTimeResult dailyResult = WorkTimeCalculator::calculateWorkTimeResult(AttendanceRecord { });
        expectEqual("daily result",
                    AttendanceFormatter::formatDailyResult(dailyResult),
                    u"[标准工时] 8小时\n\n[实际工时] 8小时\n[休息时间] 1小时\n[今日无缺]"_s);

        const WorkTimeResult exceptionalDailyResult {
            .actualWorkMinutes = 390,
            .standardWorkMinutes = 480,
            .lateMinutes = 60,
            .earlyLeaveMinutes = 30,
            .overtimeMinutes = 30,
            .missingWorkMinutes = 90,
            .totalBreakMinutes = 60,
        };
        expectEqual(
            "exceptional daily result",
            AttendanceFormatter::formatDailyResult(exceptionalDailyResult),
            u"[迟到] 1小时\n[早退] 30分钟\n[标准工时] 8小时\n\n[实际工时] 6小时30分钟\n[休息时间] 1小时\n[加班时间] 30分钟\n[缺少标准工时] 1小时30分钟"_s);

        const MonthlyStatistics statistics {
            .workDays = 2,
            .overtimeMinutes = 210,
            .missingWorkMinutes = 0,
            .mealSubsidyCount = 1,
        };
        expectEqual("monthly result",
                    AttendanceFormatter::formatMonthlySummary(QDate(2026, 8, 1), statistics, 0, true),
                    u"统计月份: 2026年8月\n工作天数: 2天\n总加班时长: 3小时30分钟\n餐补次数: 1"_s);

        const MonthlyStatistics aboveTarget {
            .workDays = 2,
            .overtimeMinutes = 310,
            .missingWorkMinutes = 45,
        };
        expectEqual(
            "monthly above target",
            AttendanceFormatter::formatMonthlySummary(QDate(2026, 8, 1), aboveTarget, 150, false),
            u"统计月份: 2026年8月\n工作天数: 2天\n均加班时间: 2.583小时\n余加班时间: 10分钟\n缺少标准工时: 45分钟\n"_s);

        const MonthlyStatistics belowTarget {
            .workDays = 2,
            .overtimeMinutes = 290,
        };
        expectEqual("monthly below target",
                    AttendanceFormatter::formatMonthlySummary(QDate(2026, 8, 1), belowTarget, 150, false),
                    u"统计月份: 2026年8月\n工作天数: 2天\n均加班时间: 2.417小时\n缺加班时间: 10分钟\n"_s);
    }

    void testMonthlyCsv()
    {
        using namespace Qt::StringLiterals;
        const QDate first(2024, 2, 1);
        AttendanceRecord shortDay;
        shortDay.schedule.workStartTime = QTime(8, 0);
        AttendanceRecord lateDay;
        lateDay.departureTime = QTime(20, 0);
        lateDay.schedule.mealSubsidyTime = QTime(19, 0);
        lateDay.needAverageCal = false;
        const QMap<QDate, AttendanceRecord> records { { first, shortDay },
                                                      { first.addDays(28), lateDay },
                                                      { first.addDays(-1), lateDay } };
        const QSet<QDate> corrupt { first.addDays(1), first.addMonths(1) };
        const auto report = AttendanceStatistics::buildMonthlyReport(
            first.addDays(28),
            records,
            corrupt,
            { .mealEnabled = true, .offsetEnabled = true, .targetMinutesPerDay = 95 });
        expectEqual("report normalizes month", report.month == first, true);
        expectEqual("report includes readable and corrupt dates", report.days.size() == 3, true);
        expectEqual("report net overtime", report.totals.overtimeMinutes, 30);
        const auto bytes = MonthlyCsv::render(report);
        expectEqual("CSV BOM", bytes.startsWith(QByteArray::fromHex("efbbbf")), true);
        const auto text = QString::fromUtf8(bytes);
        const auto rows = text.split(u"\r\n"_s, Qt::SkipEmptyParts);
        expectEqual("CSV line endings", text.count(u'\n') == rows.size(), true);
        for (const auto& row : rows) {
            expectEqual("CSV consistent columns", row.count(u',') == 11, true);
        }
        expectEqual("CSV saved work start", rows.value(1), u"明细,2024-02-01,09:00,18:00,480,0,60,是,否,,,"_s);
        expectEqual("CSV unreadable day", rows.value(2), u"明细,2024-02-02,,,,,,,,记录损坏，未计入月度统计,,"_s);
        expectEqual("CSV saved threshold and excluded day",
                    rows.value(3),
                    u"明细,2024-02-29,09:00,20:00,570,90,0,否,是,,,"_s);
        expectEqual("CSV filters adjacent months", text.contains(u"2024-01") || text.contains(u"2024-03"), false);
        expectEqual("CSV monthly offset",
                    text.contains(u",月度加班（分钟）,30\r\n") && text.contains(u",月度缺口（分钟）,0\r\n"),
                    true);
        expectEqual("CSV exact target and count",
                    text.contains(u",目标差额（分钟）,-65\r\n") && text.contains(u",餐补次数,1\r\n"),
                    true);
        const auto raw = QString::fromUtf8(MonthlyCsv::render(first, records, corrupt, false, false, 0));
        expectEqual("CSV keeps average with zero target", raw.contains(u",日均加班（分钟）,90\r\n"), true);
        expectEqual("CSV disabled rules",
                    raw.contains(u",月度加班（分钟）,90\r\n") && raw.contains(u",月度缺口（分钟）,60\r\n") &&
                        !raw.contains(u",目标差额（分钟）,") && !raw.contains(u",餐补次数,"),
                    true);
        const auto empty = QString::fromUtf8(MonthlyCsv::render(first, { }, { }, true, true, 95));
        expectEqual("CSV empty month",
                    !empty.contains(u"明细,") && !empty.contains(u",日均加班（分钟）,") &&
                        empty.contains(u",月度加班（分钟）,0\r\n"),
                    true);
    }

    void testForecastAndPending()
    {
        using namespace Qt::StringLiterals;
        const QDate date(2026, 8, 1);
        AttendanceRecord night;
        night.departureTime = QTime(1, 0);
        night.nextDay = true;
        auto draft = night;
        draft.state = RecordState::Pending;
        draft.departureTime = { };
        draft.nextDay = false;
        auto marker = draft;
        marker.state = RecordState::Marker;
        marker.dayType = DayType::Leave;
        marker.arrivalTime = { };
        const MonthlyRules rules { true, true, 150 };
        const auto report = AttendanceStatistics::buildMonthlyReport(
            date,
            { { date, night }, { date.addDays(1), draft }, { date.addDays(2), marker } },
            { },
            rules);
        expectEqual("pending count", report.totals.pendingDays, 1);
        expectEqual("attendance excludes markers and drafts", report.totals.attendanceDays, 1);
        expectEqual("targets exclude markers and drafts", report.totals.workDays, 1);
        expectEqual("overnight meal", report.totals.mealSubsidyCount, 1);
        expectEqual("actual total", report.totals.actualWorkMinutes, 870);
        const auto csv = QString::fromUtf8(MonthlyCsv::render(report));
        expectEqual("export notes and overnight",
                    csv.contains(u"次日 01:00") && csv.contains(u"待下班") && csv.contains(u"请假"),
                    true);
        AttendanceRecord candidate;
        candidate.departureTime = QTime(21, 0);
        MonthlyStatistics prior { .workDays = 1, .missingWorkMinutes = 60 };
        const auto forecast = AttendanceStatistics::forecast(candidate, prior, rules);
        expectEqual("full duration", forecast.standard.value_or(-1), 1080);
        expectEqual("target after dinner", forecast.dailyTarget.value_or(-1), 1260);
        expectEqual("monthly offset overnight", forecast.monthlyTarget.value_or(-1), 1470);
        expectEqual("projected net average", forecast.projectedAverage == 45.0, true);
        const auto complete = AttendanceFormatter::forecastGuidance(candidate, forecast, rules, false);
        const auto pendingForecast = AttendanceStatistics::forecast(draft, prior, rules);
        const auto pending = AttendanceFormatter::forecastGuidance(draft, pendingForecast, rules, false);
        expectEqual("pending and complete share thresholds", complete.mid(0, pending.size()) == pending, true);
        expectEqual("thresholds retain next day", pending.contains(u"月均达标 次日 00:30"_s), true);
        expectEqual("only complete estimates average", complete.size() == pending.size() + 1, true);
        const auto incomplete = AttendanceFormatter::forecastGuidance(candidate, forecast, rules, true);
        expectEqual("missing records hide unreliable average",
                    incomplete.contains(u"月均达标 数据不全"_s) && incomplete.size() == pending.size(),
                    true);
        expectEqual("draft can forecast",
                    AttendanceStatistics::forecast(draft, { }, rules).dailyTarget.value_or(-1),
                    1260);
        expectEqual("unreachable target",
                    AttendanceStatistics::forecast(candidate, { }, { true, true, 1440 }).dailyTarget.has_value(),
                    false);
        candidate.needAverageCal = false;
        const auto noTarget = AttendanceStatistics::forecast(candidate, { }, rules);
        expectEqual("no denominator", noTarget.projectedAverage.has_value(), false);
        expectEqual(
            "no monthly target without eligible days",
            AttendanceFormatter::forecastGuidance(candidate, noTarget, rules, false).join(u' ').contains(u"月均达标"),
            false);
        const auto priorOnly = AttendanceStatistics::forecast(candidate, prior, rules);
        expectEqual("earlier eligible days still count", priorOnly.targetDays, 1);
        expectEqual(
            "prior days keep the monthly forecast",
            AttendanceFormatter::forecastGuidance(candidate, priorOnly, rules, false).join(u' ').contains(u"月均达标"),
            true);
    }
} // namespace

int main()
{
    testMonthlyCalculation();
    testForecastAndPending();
    testWeekendReport();
    testFormatting();
    testMonthlyCsv();
    return failures == 0 ? 0 : 1;
}
