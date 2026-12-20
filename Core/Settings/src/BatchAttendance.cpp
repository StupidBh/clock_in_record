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

std::expected<BatchAttendance::CsvPreview, QString> BatchAttendance::previewCsv(const QByteArray& csv,
                                                                                const QSettings& store,
                                                                                QDateTime now,
                                                                                const WorkSchedule& schedule,
                                                                                const ShiftCycle& cycle)
{
    if (!now.isValid() || AttendanceSettings::hasNewerStorageVersion(store)) {
        return std::unexpected(u"请检查系统时间和本机数据版本。"_s);
    }
    if (csv.size() > MaxCsvBytes || !csv.isValidUtf8() || csv.contains('\0')) {
        return std::unexpected(u"请选择不超过 64 KiB 的 UTF-8 CSV 文件。"_s);
    }
    auto lines = QString::fromUtf8(csv).replace(u"\r\n"_s, u"\n"_s).split(u'\n');
    if (lines.last().isEmpty()) {
        lines.removeLast();
    }
    if (lines.size() < 2 || lines.size() > 367) {
        return std::unexpected(u"需要一行表头和 1 至 366 行打卡数据。"_s);
    }
    // Only dates, times and flags are accepted. None of these fields can contain a comma or a quote.
    const auto fields = [](const QString& line) {
        auto parts = line.split(u',');
        for (auto& part : parts) {
            part = part.trimmed();
            if (part.size() >= 2 && part.startsWith(u'"') && part.endsWith(u'"')) {
                part = part.mid(1, part.size() - 2);
            }
        }
        return parts;
    };
    const auto header = fields(lines.first());
    if (header != QStringList { u"date"_s, u"arrival"_s, u"departure"_s, u"nextDay"_s } &&
        header != QStringList { u"日期"_s, u"上班"_s, u"下班"_s, u"次日"_s }) {
        return std::unexpected(u"第 1 行表头不匹配。"_s);
    }
    CsvPreview preview;
    QSet<QDate> seen;
    for (int i = 1; i < lines.size(); ++i) {
        const auto row = fields(lines.at(i));
        const auto date = QDate::fromString(row.value(0), Qt::ISODate);
        if (row.size() != 4 || !date.isValid() || date.toString(Qt::ISODate) != row.at(0) || seen.contains(date)) {
            return std::unexpected(u"第 %1 行列数或日期错误，或上班日期重复。"_s.arg(i + 1));
        }
        seen.insert(date);
        auto record = AttendanceRecords::planned(date, schedule, cycle);
        record.arrivalTime = QTime::fromString(row.at(1), u"HH:mm"_s);
        record.departureTime = QTime::fromString(row.at(2), u"HH:mm"_s);
        record.nextDay = row.at(3) == u"1";
        if ((!record.nextDay && row.at(3) != u"0") || record.arrivalTime.toString(u"HH:mm"_s) != row.at(1) ||
            record.departureTime.toString(u"HH:mm"_s) != row.at(2) || !AttendanceRecords::validRecord(date, record)) {
            return std::unexpected(u"第 %1 行时间或次日标记错误，每班须在 1 分钟至 24 小时之间。"_s.arg(i + 1));
        }
        const auto end = date.addDays(record.nextDay ? 1 : 0);
        if (end > now.date() || (end == now.date() && record.departureTime > now.time())) {
            preview.skipped << row.at(0) + u"  下班时间在未来";
            continue;
        }
        const auto current = AttendanceSettings::loadRecord(store, date, schedule);
        if (current || current.error() != AttendanceSettings::RecordReadError::Missing) {
            preview.skipped << row.at(0) + (current ? u"  已有记录或标注"_s : u"  本机记录无法读取"_s);
            continue;
        }
        preview.changes.insert(date, Change { std::nullopt, record });
    }
    if (store.status() != QSettings::NoError) {
        return std::unexpected(u"无法读取本机数据，请检查存储权限。"_s);
    }
    return preview;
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
