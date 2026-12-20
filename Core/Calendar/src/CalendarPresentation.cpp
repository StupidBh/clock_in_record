#include "Calendar/CalendarPresentation.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"

using namespace Qt::StringLiterals;
using AttendanceTheme::DayTone;

namespace {
    QString duration(const int minutes, const QChar separator = u':')
    {
        return u"%1%2%3"_s.arg(minutes / 60).arg(separator).arg(minutes % 60, 2, 10, u'0');
    }
} // namespace

CalendarAttendanceData
    CalendarPresentation::describe(const AttendanceRecord& record, const MonthlyRules rules, const bool hours)
{
    CalendarAttendanceData cell;
    const auto type = AttendanceFormatter::dayTypeName(record.dayType);
    const auto extra = AttendanceFormatter::dayDetails(record.details);
    const auto summary = extra.isEmpty() ? QString() : u'\n' + extra.join(u'\n');
    cell.hasNote = !extra.isEmpty();
    if (record.state == RecordState::Marker) {
        cell.primary = cell.compact = record.dayType == DayType::Automatic ? u"备忘"_s : type;
        cell.details = cell.primary + summary;
        cell.tone = DayTone::Marker;
        return cell;
    }
    cell.nextDay = record.nextDay;
    cell.primary = record.arrivalTime.toString(u"HH:mm"_s);
    cell.secondary = AttendanceFormatter::departureText(record);
    cell.details = cell.primary + u" — " + cell.secondary + summary;
    if (record.dayType != DayType::Automatic) {
        cell.details += u" · " + type;
        cell.badge += type.left(2);
    }
    if (!record.needAverageCal) {
        cell.details += u"\n不计入加班目标";
        cell.badge += u"不计";
    }
    if (AttendanceStatistics::countsMealSubsidy(record, rules.mealEnabled)) {
        cell.details += u"\n餐补";
        cell.meal = true;
    }
    if (record.state == RecordState::Pending) {
        cell.tone = DayTone::Pending;
        cell.compact = cell.secondary;
        return cell;
    }
    const auto raw = WorkTimeCalculator::calculateWorkTimeResult(record);
    const auto result = WorkTimeCalculator::applyOvertimeOffset(raw, rules.offsetEnabled);
    cell.details += u"\n抵扣前\n" + AttendanceFormatter::formatDailyResult(raw);
    cell.tone = result.missingWorkMinutes ? DayTone::Short : result.overtimeMinutes ? DayTone::Extra : DayTone::Normal;
    cell.hours = hours;
    if (hours) {
        cell.primary = duration(result.actualWorkMinutes);
        cell.secondary = result.missingWorkMinutes ? u"缺"_s + duration(result.missingWorkMinutes)
                         : result.overtimeMinutes  ? u"+"_s + duration(result.overtimeMinutes)
                                                   : u"达标"_s;
        cell.compact = duration(result.actualWorkMinutes, u'h');
    }
    else {
        cell.secondary = record.departureTime.toString(u"HH:mm"_s);
        cell.compact = u"离"_s + cell.secondary;
    }
    return cell;
}

CalendarPresentation::Grid CalendarPresentation::buildGrid(const RecordRange& visible,
                                                           const MonthlyReview& review,
                                                           const ShiftCycle& cycle,
                                                           const GridOptions& options,
                                                           const QPalette& palette)
{
    Grid grid;
    for (int i = 0; i < GridDays; ++i) {
        const auto date = options.first.addDays(i);
        const auto record = visible.records.constFind(date);
        const bool corrupt = visible.corruptDates.contains(date);
        const auto issues = review.issues.constFind(date);
        if (!corrupt && record == visible.records.cend() && !cycle.covers(date) && issues == review.issues.cend()) {
            continue;
        }

        auto& cell = grid.cells[date];
        if (corrupt) {
            cell.tone = DayTone::Pending;
            cell.primary = cell.compact = u"损坏"_s;
            cell.badge = u"!"_s;
            cell.details = u"无法读取，原始数据已保留。请先核对备份。"_s;
            cell.canDelete = false;
        }
        else if (record != visible.records.cend()) {
            cell = describe(*record, options.rules, options.hours);
        }
        else {
            cell.canDelete = false;
            if (cycle.covers(date)) {
                const auto shift = AttendanceRecords::planned(date, { }, cycle);
                cell.tone = DayTone::Marker;
                cell.primary = cell.compact =
                    shift.dayType == DayType::Rest ? u"排休"_s : u"班 "_s + shift.arrivalTime.toString(u"HH:mm"_s);
                cell.details = shift.dayType == DayType::Rest
                                   ? u"周期排班 · 休息"_s
                                   : u"周期排班 · %1–%2（非打卡）"_s.arg(shift.arrivalTime.toString(u"HH:mm"_s),
                                                                         shift.departureTime.toString(u"HH:mm"_s));
            }
            if (issues != review.issues.cend()) {
                cell.primary = cell.compact = u"漏卡"_s;
                cell.tone = DayTone::Short;
            }
        }
        if (corrupt || record != visible.records.cend()) {
            auto& format = grid.formats[date];
            format.setBackground(AttendanceTheme::attendanceBackground(palette, cell.tone));
            format.setForeground(AttendanceTheme::attendanceForeground(palette, cell.tone));
        }
        if (issues != review.issues.cend()) {
            cell.attention = true;
            cell.details = (cell.details + u'\n' + issues->join(u'\n')).trimmed();
        }
    }
    return grid;
}

CalendarPresentation::CellText CalendarPresentation::layout(const CalendarAttendanceData& cell,
                                                            const int badgeWidth,
                                                            const QSize bodySize,
                                                            const QFontMetrics& badgeFont,
                                                            const QFontMetrics& bodyFont)
{
    CellText text;
    const auto fits = [&](const QString& value) {
        return bodyFont.horizontalAdvance(value) <= bodySize.width();
    };
    const int line = qMax(bodyFont.height(), bodyFont.lineSpacing());
    if (cell.nextDay) {
        const auto full = u"次日"_s + cell.badge;
        if (badgeFont.horizontalAdvance(u"次日"_s) <= badgeWidth) {
            text.badge = badgeFont.horizontalAdvance(full) <= badgeWidth ? full : u"次日"_s;
        }
        else {
            const auto compact = u"次"_s + cell.secondary;
            if (!cell.hours && bodySize.height() >= line && fits(compact)) {
                text.body = compact;
                return text;
            }
            if (badgeFont.horizontalAdvance(u"+1"_s) <= badgeWidth) {
                text.badge = u"+1"_s;
            }
            else {
                text.body = u"+1"_s;
                return text;
            }
        }
    }
    else {
        text.badge = badgeFont.elidedText(cell.badge, Qt::ElideRight, qMax(0, badgeWidth));
    }
    if (bodySize.height() < line) {
        return text;
    }
    const auto range = cell.primary + u" – " + cell.secondary;
    if (cell.secondary.isEmpty()) {
        text.body = bodyFont.elidedText(cell.primary, Qt::ElideRight, bodySize.width());
    }
    else if (fits(range)) {
        text.body = range;
    }
    else if (bodySize.height() >= 2 * line && fits(cell.primary) && fits(cell.secondary)) {
        text.body = cell.primary + u'\n' + cell.secondary;
    }
    else {
        const auto tight = cell.primary + u'–' + cell.secondary;
        text.body = fits(tight) ? tight : bodyFont.elidedText(cell.compact, Qt::ElideRight, bodySize.width());
    }
    return text;
}
