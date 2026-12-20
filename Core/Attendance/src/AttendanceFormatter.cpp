#include "Attendance/AttendanceFormatter.h"

using namespace Qt::StringLiterals;

namespace AttendanceFormatter {
    QString formatMinutes(const int minutes)
    {
        const int absoluteMinutes = minutes < 0 ? -minutes : minutes;
        const QString sign = minutes < 0 ? u"-"_s : QString();
        const int hours = absoluteMinutes / 60;
        const int remainingMinutes = absoluteMinutes % 60;
        if (hours == 0) {
            return u"%1%2分钟"_s.arg(sign).arg(remainingMinutes);
        }
        if (remainingMinutes == 0) {
            return u"%1%2小时"_s.arg(sign).arg(hours);
        }
        return u"%1%2小时%3分钟"_s.arg(sign).arg(hours).arg(remainingMinutes);
    }

    QString ranges(const QList<MinuteRange>& intervals)
    {
        const auto clock = [](int minute) {
            return u"%1:%2"_s.arg(minute / 60, 2, 10, u'0').arg(minute % 60, 2, 10, u'0');
        };
        QStringList items;
        for (const auto [start, end] : intervals) {
            items << clock(start) + u'-' + clock(end);
        }
        return items.join(u", "_s);
    }

    QStringList dayDetails(const DayDetails& details)
    {
        QStringList result;
        if (!details.gaps.isEmpty()) {
            result << u"离岗：" + ranges(details.gaps);
        }
        if (!details.leave.isEmpty()) {
            result << u"请假：" + ranges(details.leave);
        }
        if (!details.note.isEmpty()) {
            result << u"备注：" + details.note;
        }
        if (!details.tags.isEmpty()) {
            result << u"标签：" + details.tags.join(u'、');
        }
        return result;
    }

    QString dayTypeName(DayType type)
    {
        switch (type) {
        case DayType::Workday: return u"调班工作日"_s;
        case DayType::Rest   : return u"调休日"_s;
        case DayType::Holiday: return u"节假日"_s;
        case DayType::Leave  : return u"请假"_s;
        default              : return u"按星期"_s;
        }
    }

    QString departureText(const AttendanceRecord& record)
    {
        if (record.state == RecordState::Pending) {
            return u"待下班"_s;
        }
        return (record.nextDay ? u"次日 "_s : QString()) + record.departureTime.toString(u"HH:mm"_s);
    }

    QString forecastTime(std::optional<int> minutes)
    {
        if (!minutes) {
            return u"--"_s;
        }
        return (*minutes >= 1440 ? u"次日 "_s : QString()) + QTime(0, 0).addSecs(*minutes * 60).toString(u"HH:mm"_s);
    }

    QStringList forecastGuidance(const AttendanceRecord& shift,
                                 const DepartureForecast& forecast,
                                 MonthlyRules rules,
                                 bool incompleteMonth)
    {
        QStringList guidance;
        if (!shift.allWorkIsOvertime) {
            guidance << u"满标准时长 %1"_s.arg(forecastTime(forecast.standard));
        }
        if (rules.targetMinutesPerDay > 0) {
            guidance << u"当日目标 %1"_s.arg(forecastTime(forecast.dailyTarget));
            if (forecast.targetDays > 0 || incompleteMonth) {
                const auto time = incompleteMonth ? u"数据不全"_s : forecastTime(forecast.monthlyTarget);
                guidance << u"月均达标 %1"_s.arg(time);
            }
        }
        if (rules.mealEnabled) {
            guidance << u"餐补 %1"_s.arg(shift.schedule.mealSubsidyTime.toString(u"HH:mm"_s));
        }
        if (forecast.projectedAverage && !incompleteMonth) {
            const auto average = formatMinutes(qRound(*forecast.projectedAverage));
            guidance << u"按所填离开时间，预计日均加班 %1"_s.arg(average);
        }
        else if (incompleteMonth && rules.targetMinutesPerDay == 0) {
            guidance << u"日均加班 数据不全"_s;
        }
        return guidance;
    }

    QString formatDailyResult(const WorkTimeResult& result)
    {
        QString resultText;

        if (result.lateMinutes > 0) {
            resultText += u"[迟到] %1\n"_s.arg(formatMinutes(result.lateMinutes));
        }
        if (result.earlyLeaveMinutes > 0) {
            resultText += u"[早退] %1\n"_s.arg(formatMinutes(result.earlyLeaveMinutes));
        }

        resultText += u"[标准工时] %1\n\n"_s.arg(formatMinutes(result.standardWorkMinutes));
        resultText += u"[实际工时] %1\n"_s.arg(formatMinutes(result.actualWorkMinutes));

        if (result.totalBreakMinutes > 0) {
            resultText += u"[休息时间] %1\n"_s.arg(formatMinutes(result.totalBreakMinutes));
        }
        if (result.overtimeMinutes > 0) {
            resultText += u"[加班时间] %1\n"_s.arg(formatMinutes(result.overtimeMinutes));
        }
        if (result.missingWorkMinutes > 0) {
            resultText += u"[缺少标准工时] %1"_s.arg(formatMinutes(result.missingWorkMinutes));
        }
        if (result.overtimeMinutes == 0 && result.missingWorkMinutes == 0) {
            resultText += u"[今日无缺]"_s;
        }

        return resultText;
    }

    QString formatMonthlySummary(const QDate& month,
                                 const MonthlyStatistics& statistics,
                                 const int targetMinutesPerDay,
                                 const bool mealSubsidyEnabled)
    {
        QString summary = u"统计月份: %1年%2月\n"_s.arg(month.year()).arg(month.month());
        summary += u"工作天数: %1天\n"_s.arg(statistics.workDays);

        const int difference = statistics.targetDifference(targetMinutesPerDay);
        if (targetMinutesPerDay == 0) {
            summary += u"总加班时长: %1\n"_s.arg(formatMinutes(statistics.overtimeMinutes));
        }
        else {
            if (const auto average = statistics.averageOvertimeMinutes()) {
                summary += u"均加班时间: %1小时\n"_s.arg(*average / 60.0, 0, 'f', 3);
            }
            if (difference < 0) {
                summary += u"缺加班时间: %1\n"_s.arg(formatMinutes(-difference));
            }
            else if (difference > 0) {
                summary += u"余加班时间: %1\n"_s.arg(formatMinutes(difference));
            }
        }

        if (statistics.missingWorkMinutes > 0) {
            summary += u"缺少标准工时: %1\n"_s.arg(formatMinutes(statistics.missingWorkMinutes));
        }
        if (mealSubsidyEnabled) {
            summary += u"餐补次数: %1"_s.arg(statistics.mealSubsidyCount);
        }

        return summary;
    }
} // namespace AttendanceFormatter
