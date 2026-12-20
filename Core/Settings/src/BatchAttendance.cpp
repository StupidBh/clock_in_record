#include "Settings/BatchAttendance.h"
#include "Settings/AttendanceSettings.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

std::expected<BatchAttendance::Plan, QString> BatchAttendance::plan(const Options& options,
                                                                    QDate today,
                                                                    const WorkSchedule& schedule,
                                                                    const QMap<QDate, AttendanceRecord>& records,
                                                                    const QSet<QDate>& corruptDates)
{
    const auto& first = options.first;
    const auto& last = options.last;
    if (!first.isValid() || !last.isValid() || !today.isValid() || last < first || first.year() != last.year() ||
        first.month() != last.month()) {
        return std::unexpected(u"请在同一个月内选择日期，结束日期不能早于开始日期。"_s);
    }
    Plan changes;
    for (auto date = first; date <= last; date = date.addDays(1)) {
        if ((options.weekdaysOnly && isWeekend(date)) || corruptDates.contains(date) ||
            (date >= today && options.mode != Mode::Mark && !options.includeTodayAndFuture)) {
            continue;
        }
        const auto existing = records.constFind(date);
        const bool found = existing != records.cend();
        if (options.mode == Mode::Modify ? !found || existing->state != RecordState::Complete : found) {
            continue;
        }
        auto record = found ? *existing : AttendanceRecords::planned(date, schedule, options.cycle);
        if (options.mode == Mode::Mark) {
            AttendanceRecords::setDayType(record, date, options.marker);
            record.state = RecordState::Marker;
            record.arrivalTime = { };
            record.departureTime = { };
        }
        else {
            record.arrivalTime = options.arrival;
            record.departureTime = options.departure;
            record.nextDay = options.nextDay;
        }
        if (!AttendanceRecords::validRecord(date, record)) {
            return std::unexpected(u"请检查日期类型和作息，每班须在 1 分钟至 24 小时之间。"_s);
        }
        if (!found || record != *existing) {
            changes.insert(date, Change { found ? std::optional(*existing) : std::nullopt, record });
        }
    }
    return changes;
}

std::expected<BatchAttendance::Calendar, QString> BatchAttendance::parseCalendar(const QByteArray& json)
{
    const auto rows = QJsonDocument::fromJson(json).array();
    if (rows.isEmpty() || rows.size() > 1000) {
        return std::unexpected(u"请选择含 1 至 1000 项的 JSON 数组。"_s);
    }
    const QMap<QString, DayType> types { { u"holiday"_s, DayType::Holiday },
                                         { u"rest"_s, DayType::Rest },
                                         { u"workday"_s, DayType::Workday } };
    Calendar calendar;
    for (const auto& item : rows) {
        const auto row = item.toObject();
        const auto text = row[u"date"_s].toString();
        const auto date = QDate::fromString(text, Qt::ISODate);
        const auto type = types.constFind(row[u"type"_s].toString());
        if (row.size() != 2 || !date.isValid() || date.toString(Qt::ISODate) != text || type == types.cend() ||
            calendar.contains(date)) {
            return std::unexpected(u"第 %1 项日期、类型、字段无效或日期重复，未导入。"_s.arg(calendar.size() + 1));
        }
        calendar.insert(date, *type);
    }
    return calendar;
}

BatchAttendance::Plan BatchAttendance::calendarPlan(const Calendar& calendar,
                                                    const QSettings& store,
                                                    const WorkSchedule& schedule,
                                                    bool replaceMarkers)
{
    Plan changes;
    for (const auto& [date, type] : calendar.asKeyValueRange()) {
        const auto current = AttendanceSettings::loadRecord(store, date, schedule);
        if (current ? !replaceMarkers || current->state != RecordState::Marker || current->dayType == DayType::Leave ||
                          current->dayType == type
                    : current.error() != AttendanceSettings::RecordReadError::Missing) {
            continue;
        }
        auto record = current.value_or(AttendanceRecords::createRecord(date, schedule));
        AttendanceRecords::setDayType(record, date, type);
        record.state = RecordState::Marker;
        record.arrivalTime = record.departureTime = { };
        changes.insert(date, Change { current ? std::optional(*current) : std::nullopt, record });
    }
    return changes;
}

BatchAttendance::Result BatchAttendance::apply(QSettings& store, const Plan& plan)
{
    Result result;
    for (const auto& [date, change] : plan.asKeyValueRange()) {
        const auto current = AttendanceSettings::loadRecord(store, date, change.after.schedule);
        const bool unchanged = current
                                   ? change.before == *current
                                   : !change.before && current.error() == AttendanceSettings::RecordReadError::Missing;
        if (!unchanged || !AttendanceSettings::saveRecord(store, date, change.after)) {
            result.failed = date;
            break;
        }
        if (!result.written) {
            clear();
        }
        m_latest.insert(date, change);
        ++result.written;
    }
    return result;
}

BatchAttendance::Result BatchAttendance::undo(QSettings& store)
{
    Result result;
    for (auto it = m_latest.begin(); it != m_latest.end();) {
        const auto date = it.key();
        const auto current = AttendanceSettings::loadRecord(store, date, it->after.schedule);
        if (!current || *current != it->after) {
            result.conflicts.append(date);
        }
        else if (!(it->before ? AttendanceSettings::saveRecord(store, date, *it->before)
                              : AttendanceSettings::removeRecord(store, date))) {
            result.failed = date;
            break;
        }
        else {
            ++result.written;
        }
        it = m_latest.erase(it);
    }
    return result;
}
