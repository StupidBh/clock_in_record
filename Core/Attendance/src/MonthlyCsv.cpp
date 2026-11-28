#include "Attendance/MonthlyCsv.h"
#include "Attendance/MonthlyStatisticsCalculator.h"
#include "Attendance/WorkTimeCalculator.h"

#include <array>
#include <vector>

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

    void appendRow(QByteArray& csv, const Row& row)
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

    std::vector<AttendanceRecord> records;
    for (int day = 1; day <= month.daysInMonth(); ++day) {
        const QDate date(month.year(), month.month(), day);
        Row row { };
        row[RowType] = u"明细"_s;
        row[DateOrMonth] = date.toString(Qt::ISODate);
        if (corruptDates.contains(date)) {
            row[Note] = u"记录损坏，未计入月度统计"_s;
            appendRow(csv, row);
            continue;
        }
        const auto it = visibleRecords.constFind(date);
        if (it == visibleRecords.cend()) {
            continue;
        }
        const AttendanceRecord& record = it.value();
        const WorkTimeResult work = WorkTimeCalculator::calculateWorkTimeResult(record);
        row[Arrival] = record.arrivalTime.toString(u"HH:mm"_s);
        row[Departure] = record.departureTime.toString(u"HH:mm"_s);
        row[ActualMinutes] = QString::number(work.actualWorkMinutes);
        row[RawOvertimeMinutes] = QString::number(work.overtimeMinutes);
        row[RawMissingMinutes] = QString::number(work.missingWorkMinutes);
        row[CountsTowardTarget] = yesOrNo(record.needAverageCal);
        row[MealSubsidy] = yesOrNo(MonthlyStatisticsCalculator::countsMealSubsidy(record, mealEnabled));
        appendRow(csv, row);
        records.push_back(record);
    }

    const auto totals = MonthlyStatisticsCalculator::calculate(records, mealEnabled, offsetEnabled);
    const QString monthLabel = month.toString(u"yyyy-MM"_s);
    const auto appendMetric = [&](const QString& name, const QString& value) {
        Row row { };
        row[RowType] = u"月度汇总"_s;
        row[DateOrMonth] = monthLabel;
        row[Metric] = name;
        row[Value] = value;
        appendRow(csv, row);
    };
    appendMetric(u"计入目标天数"_s, QString::number(totals.workDays));
    appendMetric(u"启用加班抵扣缺口"_s, yesOrNo(offsetEnabled));
    appendMetric(u"月度加班（分钟）"_s, QString::number(totals.overtimeMinutes));
    appendMetric(u"月度缺口（分钟）"_s, QString::number(totals.missingWorkMinutes));
    appendMetric(u"每日加班目标（分钟）"_s, QString::number(targetMinutesPerDay));
    if (const auto average = totals.averageOvertimeMinutes(); targetMinutesPerDay > 0 && average) {
        appendMetric(u"目标差额（分钟）"_s, QString::number(totals.targetDifference(targetMinutesPerDay)));
        appendMetric(u"日均加班（分钟）"_s, QString::number(qRound(*average)));
    }
    appendMetric(u"启用餐补"_s, yesOrNo(mealEnabled));
    if (mealEnabled) {
        appendMetric(u"餐补次数"_s, QString::number(totals.mealSubsidyCount));
    }
    return csv;
}
