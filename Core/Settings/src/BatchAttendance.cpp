#include "Settings/BatchAttendance.h"
#include "Settings/AttendanceSettings.h"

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
        auto record = found ? *existing : AttendanceRecords::createRecord(date, schedule);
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
