#include "Attendance/AttendanceFormatter.h"
#include "Attendance/MonthlyCsv.h"
#include "Attendance/AttendanceStatistics.h"
#include "Attendance/WorkTimeCalculator.h"
#include "TestSupport.h"

using namespace TestSupport;

namespace {
    void testCsvPrivacy()
    {
        using namespace Qt::StringLiterals;
        const QDate date(2026, 6, 1);
        AttendanceRecord day;
        day.details = { .gaps = { { 720, 840 } },
                        .leave = { { 690, 870 } },
                        .note = u"=test,\"A\""_s,
                        .tags = { u"外出"_s } };
        const auto report = AttendanceStatistics::buildMonthlyReport(date, { .records = { { date, day } } }, { });
        const auto full = QString::fromUtf8(MonthlyCsv::render(report, MonthlyCsv::DetailMode::Full));
        expectTrue("CSV labels and escapes notes", full.contains(u"备注：=test,\"\"A\"\""));
        const auto safe = QString::fromUtf8(MonthlyCsv::render(report, MonthlyCsv::DetailMode::Redacted));
        expectTrue("redaction preserves minutes without revealing private details",
                   !safe.contains(u"=test") && !safe.contains(u"外出") && !safe.contains(u"离岗") &&
                       !safe.contains(u"请假") && safe.contains(u"09:00,18:00,360"));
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
                    AttendanceStatistics::buildMonthlyReport(date,
                                                             { .records = { { date, weekend } } },
                                                             { .mealEnabled = true, .offsetEnabled = true });
                expectEqual("weekend target day independent", report.totals.workDays, included ? 1 : 0);
                expectEqual("weekend at subsidy threshold", report.totals.mealSubsidyCount, 1);
                expectEqual("weekend monthly overtime", report.totals.overtimeMinutes, allOvertime ? 630 : 150);
            }
        }
        expectFalse("weekend meal disabled", AttendanceStatistics::countsMealSubsidy(weekend, false));
        weekend.departureTime = QTime(20, 59);
        expectFalse("weekend below threshold", AttendanceStatistics::countsMealSubsidy(weekend, true));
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
        const RecordRange data {
            .records = { { first, shortDay }, { first.addDays(28), lateDay }, { first.addDays(-1), lateDay } },
            .corruptDates = { first.addDays(1), first.addMonths(1) }
        };
        const MonthlyRules rules { .mealEnabled = true, .offsetEnabled = true, .targetMinutesPerDay = 95 };
        const auto report = AttendanceStatistics::buildMonthlyReport(first.addDays(28), data, rules);
        expectEqual("excluded day contributes overtime, not target days", report.totals.workDays, 1);
        expectEqual("cross-date offset", report.totals.offsetMinutes, 60);
        expectTrue("report normalizes month", report.month == first);
        expectTrue("report includes readable and corrupt dates", report.days.size() == 3);
        expectEqual("report net overtime", report.totals.overtimeMinutes, 30);
        const auto bytes = MonthlyCsv::render(report, MonthlyCsv::DetailMode::Full);
        expectTrue("CSV BOM", bytes.startsWith(QByteArray::fromHex("efbbbf")));
        const auto text = QString::fromUtf8(bytes);
        const auto rows = text.split(u"\r\n"_s, Qt::SkipEmptyParts);
        expectTrue("CSV line endings", text.count(u'\n') == rows.size());
        for (const auto& row : rows) {
            expectTrue("CSV consistent columns", row.count(u',') == 11);
        }
        expectEqual("CSV saved work start", rows.value(1), u"明细,2024-02-01,09:00,18:00,480,0,60,是,否,,,"_s);
        expectEqual("CSV unreadable day", rows.value(2), u"明细,2024-02-02,,,,,,,,记录损坏，未计入月度统计,,"_s);
        expectEqual("CSV saved threshold and excluded day",
                    rows.value(3),
                    u"明细,2024-02-29,09:00,20:00,570,90,0,否,是,,,"_s);
        expectFalse("CSV filters adjacent months", text.contains(u"2024-01") || text.contains(u"2024-03"));
        expectTrue("CSV monthly offset",
                   text.contains(u",月度加班（分钟）,30\r\n") && text.contains(u",月度缺口（分钟）,0\r\n"));
        expectTrue("CSV exact target and count",
                   text.contains(u",目标差额（分钟）,-65\r\n") && text.contains(u",餐补次数,1\r\n"));
        const auto rawReport = AttendanceStatistics::buildMonthlyReport(first, data, { });
        const auto raw = QString::fromUtf8(MonthlyCsv::render(rawReport, MonthlyCsv::DetailMode::Redacted));
        expectTrue("CSV keeps average with zero target", raw.contains(u",日均加班（分钟）,90\r\n"));
        expectTrue("CSV disabled rules",
                   raw.contains(u",月度加班（分钟）,90\r\n") && raw.contains(u",月度缺口（分钟）,60\r\n") &&
                       !raw.contains(u",目标差额（分钟）,") && !raw.contains(u",餐补次数,"));
        const auto emptyReport = AttendanceStatistics::buildMonthlyReport(first, { }, rules);
        const auto empty = QString::fromUtf8(MonthlyCsv::render(emptyReport, MonthlyCsv::DetailMode::Redacted));
        expectTrue("CSV empty month",
                   !empty.contains(u"明细,") && !empty.contains(u",日均加班（分钟）,") &&
                       empty.contains(u",月度加班（分钟）,0\r\n"));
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
        const MonthlyRules rules { .mealEnabled = true, .offsetEnabled = true, .targetMinutesPerDay = 150 };
        const RecordRange data {
            .records = { { date, night }, { date.addDays(1), draft }, { date.addDays(2), marker } }
        };
        const auto report = AttendanceStatistics::buildMonthlyReport(date, data, rules);
        expectEqual("pending count", report.totals.pendingDays, 1);
        expectEqual("attendance excludes markers and drafts", report.totals.attendanceDays, 1);
        expectEqual("targets exclude markers and drafts", report.totals.workDays, 1);
        expectEqual("overnight meal", report.totals.mealSubsidyCount, 1);
        expectEqual("actual total", report.totals.actualWorkMinutes, 870);
        const auto csv = QString::fromUtf8(MonthlyCsv::render(report, MonthlyCsv::DetailMode::Redacted));
        expectTrue("export notes and overnight",
                   csv.contains(u"次日 01:00") && csv.contains(u"待下班") && csv.contains(u"请假"));
        AttendanceRecord candidate;
        candidate.departureTime = QTime(21, 0);
        MonthlyStatistics prior { .workDays = 1, .missingWorkMinutes = 60 };
        const auto forecast = AttendanceStatistics::forecast(candidate, prior, rules);
        expectEqual("full duration", forecast.standard.value_or(-1), 1080);
        expectEqual("target after dinner", forecast.dailyTarget.value_or(-1), 1260);
        expectEqual("monthly offset overnight", forecast.monthlyTarget.value_or(-1), 1470);
        expectTrue("projected net average", forecast.projectedAverage == 45.0);
        const auto complete = AttendanceFormatter::forecastGuidance(candidate, forecast, rules, false);
        const auto pendingForecast = AttendanceStatistics::forecast(draft, prior, rules);
        const auto pending = AttendanceFormatter::forecastGuidance(draft, pendingForecast, rules, false);
        expectTrue("pending and complete share thresholds", complete.mid(0, pending.size()) == pending);
        expectTrue("thresholds retain next day", pending.contains(u"月均达标 次日 00:30"_s));
        expectTrue("only complete estimates average", complete.size() == pending.size() + 1);
        const auto incomplete = AttendanceFormatter::forecastGuidance(candidate, forecast, rules, true);
        expectTrue("missing records hide unreliable average",
                   incomplete.contains(u"月均达标 数据不全"_s) && incomplete.size() == pending.size());
        expectEqual("draft can forecast",
                    AttendanceStatistics::forecast(draft, { }, rules).dailyTarget.value_or(-1),
                    1260);
        const auto unreachable = AttendanceStatistics::forecast(candidate, { }, { .targetMinutesPerDay = 1440 });
        expectFalse("unreachable target", unreachable.dailyTarget.has_value());
        candidate.needAverageCal = false;
        const auto noTarget = AttendanceStatistics::forecast(candidate, { }, rules);
        expectFalse("no denominator", noTarget.projectedAverage.has_value());
        const auto hasMonthlyGoal = [&](const DepartureForecast& value) {
            return AttendanceFormatter::forecastGuidance(candidate, value, rules, false)
                .join(u' ')
                .contains(u"月均达标");
        };
        expectFalse("no monthly target without eligible days", hasMonthlyGoal(noTarget));
        const auto priorOnly = AttendanceStatistics::forecast(candidate, prior, rules);
        expectEqual("earlier eligible days still count", priorOnly.targetDays, 1);
        expectTrue("prior days keep the monthly forecast", hasMonthlyGoal(priorOnly));
    }
} // namespace

int main()
{
    testCsvPrivacy();
    testForecastAndPending();
    testWeekendReport();
    testFormatting();
    testMonthlyCsv();
    return failures == 0 ? 0 : 1;
}
