#include "Calendar/CalendarPresentation.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"

using namespace Qt::StringLiterals;
using AttendanceTheme::DayTone;

namespace {
    QString duration(int minutes, QChar separator = u':')
    {
        return u"%1%2%3"_s.arg(minutes / 60).arg(separator).arg(minutes % 60, 2, 10, u'0');
    }
} // namespace

CalendarAttendanceData CalendarPresentation::describe(const AttendanceRecord& record, MonthlyRules rules, bool hours)
{
    CalendarAttendanceData cell;
    const auto type = AttendanceFormatter::dayTypeName(record.dayType);
    const auto extra = AttendanceFormatter::dayDetails(record.details);
    const auto summary = extra.isEmpty() ? QString() : u'\n' + extra.join(u'\n');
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
    if (!extra.isEmpty()) {
        cell.badge += u"注";
    }
    if (record.dayType != DayType::Automatic) {
        cell.details += u" · " + type;
        cell.badge += type.left(2);
    }
    if (!record.needAverageCal) {
        cell.details += u"\n不计入加班目标";
    }
    if (AttendanceStatistics::countsMealSubsidy(record, rules.mealEnabled)) {
        cell.details += u"\n餐补";
        cell.badge += u"餐";
    }
    if (!record.needAverageCal) {
        cell.badge += u"不计";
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

CalendarPresentation::CellText CalendarPresentation::layout(const CalendarAttendanceData& cell,
                                                            int badgeWidth,
                                                            QSize bodySize,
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
