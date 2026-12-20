#include "Attendance/MonthlyCsv.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/AttendanceStatistics.h"

#include <array>

using namespace Qt::StringLiterals;

namespace {
    enum Column
    {
        RowType,
        DateOrMonth,
        Arrival,
        Departure,
        ActualMinutes,
        RawOvertimeMinutes,
        RawMissingMinutes,
        CountsTowardTarget,
        MealSubsidy,
        Note,
        Metric,
        Value,
        ColumnCount
    };

    using Row = std::array<QString, ColumnCount>;

    template<std::size_t N = ColumnCount>
    void appendRow(QByteArray& csv, const std::array<QString, N>& row)
    {
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (i != 0) {
                csv += ',';
            }
            QByteArray field = row[i].toUtf8();
            if (field.contains(',') || field.contains('"') || field.contains('\r') || field.contains('\n')) {
                field.replace("\"", "\"\"");
                csv += '"';
                csv += field;
                csv += '"';
            }
            else {
                csv += field;
            }
        }
        csv += "\r\n";
    }

    QString yesOrNo(bool value)
    {
        return value ? u"是"_s : u"否"_s;
    }
} // namespace

QByteArray MonthlyCsv::render(const QDate& month,
                              const QMap<QDate, AttendanceRecord>& visibleRecords,
                              const QSet<QDate>& corruptDates,
                              bool mealEnabled,
                              bool offsetEnabled,
                              int targetMinutesPerDay)
{
    return render(AttendanceStatistics::buildMonthlyReport(
        month,
        visibleRecords,
        corruptDates,
        { .mealEnabled = mealEnabled, .offsetEnabled = offsetEnabled, .targetMinutesPerDay = targetMinutesPerDay }));
}

QByteArray MonthlyCsv::render(const MonthlyReport& report, DetailMode mode)
{
    const auto& month = report.month;
    const auto& [mealEnabled, offsetEnabled, targetMinutesPerDay] = report.rules;
    const auto& totals = report.totals;
    if (!month.isValid()) {
        return { };
    }
    QByteArray csv("\xEF\xBB\xBF", 3);
    appendRow(csv,
              { u"行类型"_s,
                u"日期或月份"_s,
                u"到达时间"_s,
                u"离开时间"_s,
                u"实际工时（分钟）"_s,
                u"抵扣前加班（分钟）"_s,
                u"抵扣前缺口（分钟）"_s,
                u"是否计入目标"_s,
                u"餐补"_s,
                u"说明"_s,
                u"月度指标"_s,
                u"数值"_s });

    for (const auto& [date, day] : report.days.asKeyValueRange()) {
        Row row { };
        row[RowType] = u"明细"_s;
        row[DateOrMonth] = date.toString(Qt::ISODate);
        if (!day) {
            row[Note] = u"记录损坏，未计入月度统计"_s;
        }
        else if (day->record.state != RecordState::Complete) {
            row[Arrival] = day->record.arrivalTime.toString(u"HH:mm"_s);
            row[Note] = day->record.state == RecordState::Pending
                            ? u"待下班，未计入月度统计"_s
                            : AttendanceFormatter::dayTypeName(day->record.dayType);
        }
        else {
            if (day->record.dayType != DayType::Automatic) {
                row[Note] = AttendanceFormatter::dayTypeName(day->record.dayType);
            }
            row[Arrival] = day->record.arrivalTime.toString(u"HH:mm"_s);
            row[Departure] = AttendanceFormatter::departureText(day->record);
            row[ActualMinutes] = QString::number(day->rawWork.actualWorkMinutes);
            row[RawOvertimeMinutes] = QString::number(day->rawWork.overtimeMinutes);
            row[RawMissingMinutes] = QString::number(day->rawWork.missingWorkMinutes);
            row[CountsTowardTarget] = yesOrNo(day->record.needAverageCal);
            row[MealSubsidy] = yesOrNo(day->countsMeal);
        }
        if (mode == DetailMode::Full && day && day->record.details != DayDetails { }) {
            auto details = AttendanceFormatter::dayDetails(day->record.details);
            if (!row[Note].isEmpty()) {
                details.prepend(row[Note]);
            }
            row[Note] = details.join(u"；"_s);
        }
        appendRow(csv, row);
    }

    const QString monthLabel = month.toString(u"yyyy-MM"_s);
    const auto appendMetric = [&](const QString& name, const QString& value) {
        Row row { };
        row[RowType] = u"月度汇总"_s;
        row[DateOrMonth] = monthLabel;
        row[Metric] = name;
        row[Value] = value;
        appendRow(csv, row);
    };
    appendMetric(u"出勤天数"_s, QString::number(totals.attendanceDays));
    appendMetric(u"待下班天数"_s, QString::number(totals.pendingDays));
    appendMetric(u"实际工时（分钟）"_s, QString::number(totals.actualWorkMinutes));
    appendMetric(u"抵扣前加班（分钟）"_s, QString::number(totals.overtimeMinutes + totals.offsetMinutes));
    appendMetric(u"抵扣前缺口（分钟）"_s, QString::number(totals.missingWorkMinutes + totals.offsetMinutes));
    appendMetric(u"已抵扣（分钟）"_s, QString::number(totals.offsetMinutes));
    appendMetric(u"计入目标天数"_s, QString::number(totals.workDays));
    appendMetric(u"启用加班抵扣缺口"_s, yesOrNo(offsetEnabled));
    appendMetric(u"月度加班（分钟）"_s, QString::number(totals.overtimeMinutes));
    appendMetric(u"月度缺口（分钟）"_s, QString::number(totals.missingWorkMinutes));
    appendMetric(u"每日加班目标（分钟）"_s, QString::number(targetMinutesPerDay));
    if (const auto average = totals.averageOvertimeMinutes()) {
        if (targetMinutesPerDay > 0) {
            appendMetric(u"目标差额（分钟）"_s, QString::number(totals.targetDifference(targetMinutesPerDay)));
        }
        appendMetric(u"日均加班（分钟）"_s, QString::number(qRound(*average)));
    }
    appendMetric(u"启用餐补"_s, yesOrNo(mealEnabled));
    if (mealEnabled) {
        appendMetric(u"餐补次数"_s, QString::number(totals.mealSubsidyCount));
    }
    return csv;
}

QByteArray MonthlyCsv::renderAnnual(int year, const AnnualStatistics& report, MonthlyRules rules)
{
    if (year < 1 || year > 9999) {
        return { };
    }
    QByteArray csv("\xEF\xBB\xBF", 3);
    constexpr std::size_t columns = 15;
    appendRow<columns>(csv,
                       { u"期间"_s,
                         u"出勤天数"_s,
                         u"计入目标天数"_s,
                         u"实际工时（分钟）"_s,
                         u"抵扣前加班（分钟）"_s,
                         u"抵扣前缺口（分钟）"_s,
                         u"已抵扣（分钟）"_s,
                         u"结算加班（分钟）"_s,
                         u"结算缺口（分钟）"_s,
                         u"日均加班（分钟）"_s,
                         u"目标总计（分钟）"_s,
                         u"目标差额（分钟）"_s,
                         u"餐补次数"_s,
                         u"待下班天数"_s,
                         u"损坏天数"_s });
    const auto append = [&](const QString& period, const MonthlyStatistics& stats) {
        const auto average = stats.averageOvertimeMinutes();
        const bool target = average && rules.targetMinutesPerDay;
        appendRow<columns>(csv,
                           { period,
                             QString::number(stats.attendanceDays),
                             QString::number(stats.workDays),
                             QString::number(stats.actualWorkMinutes),
                             QString::number(stats.overtimeMinutes + stats.offsetMinutes),
                             QString::number(stats.missingWorkMinutes + stats.offsetMinutes),
                             QString::number(stats.offsetMinutes),
                             QString::number(stats.overtimeMinutes),
                             QString::number(stats.missingWorkMinutes),
                             average ? QString::number(qRound(*average)) : QString(),
                             target ? QString::number(stats.workDays * rules.targetMinutesPerDay) : QString(),
                             target ? QString::number(stats.targetDifference(rules.targetMinutesPerDay)) : QString(),
                             rules.mealEnabled ? QString::number(stats.mealSubsidyCount) : QString(),
                             QString::number(stats.pendingDays),
                             QString::number(stats.unreadableDays) });
    };
    for (int i = 0; i < 12; ++i) {
        append(QDate(year, i + 1, 1).toString(u"yyyy-MM"_s), report.months[i]);
    }
    for (int i = 0; i < 4; ++i) {
        const auto quarter = AttendanceStatistics::sumMonths(std::span(report.months).subspan(i * 3, 3));
        append(u"%1-Q%2"_s.arg(year).arg(i + 1), quarter);
    }
    append(u"%1 全年"_s.arg(year), report.totals);
    return csv;
}
