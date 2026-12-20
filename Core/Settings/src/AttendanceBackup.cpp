#include "Settings/AttendanceBackup.h"
#include "Settings/DetailCodec.h"
#include "Attendance/WorkTimeCalculator.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

using namespace Qt::StringLiterals;
using namespace AttendanceBackup;

namespace {
    constexpr qint64 MaxSize = 64 * 1024 * 1024;
    constexpr auto RemindersKey = "tray/reminders"_L1;

    QString timeText(QTime time)
    {
        return time.toString(u"HH:mm"_s);
    }

    QTime timeValue(const QJsonValue& value)
    {
        return QTime::fromString(value.toString(), u"HH:mm"_s);
    }

    QJsonObject encodeSchedule(const WorkSchedule& s)
    {
        return { { u"workStart"_s, timeText(s.workStartTime) },      { u"workEnd"_s, timeText(s.workEndTime) },
                 { u"lunchStart"_s, timeText(s.lunchBreakStart) },   { u"lunchEnd"_s, timeText(s.lunchBreakEnd) },
                 { u"dinnerStart"_s, timeText(s.dinnerBreakStart) }, { u"dinnerEnd"_s, timeText(s.dinnerBreakEnd) },
                 { u"mealSubsidy"_s, timeText(s.mealSubsidyTime) } };
    }

    WorkSchedule decodeSchedule(const QJsonObject& s)
    {
        return { timeValue(s[u"workStart"_s]),  timeValue(s[u"workEnd"_s]),     timeValue(s[u"lunchStart"_s]),
                 timeValue(s[u"lunchEnd"_s]),   timeValue(s[u"dinnerStart"_s]), timeValue(s[u"dinnerEnd"_s]),
                 timeValue(s[u"mealSubsidy"_s]) };
    }

    QJsonObject encode(const Snapshot& data, int version = 3)
    {
        const bool legacy = version == 1;
        QJsonArray records;
        for (const auto& [date, record] : data.records.asKeyValueRange()) {
            const QJsonValue details = legacy ? QJsonValue::Undefined : QJsonValue(DetailCodec::encode(record.details));
            records.append(QJsonObject { { u"date"_s, date.toString(Qt::ISODate) },
                                         { u"schedule"_s, encodeSchedule(record.schedule) },
                                         { u"arrival"_s, timeText(record.arrivalTime) },
                                         { u"departure"_s, timeText(record.departureTime) },
                                         { u"state"_s, static_cast<int>(record.state) },
                                         { u"dayType"_s, static_cast<int>(record.dayType) },
                                         { u"nextDay"_s, record.nextDay },
                                         { u"needAverageCal"_s, record.needAverageCal },
                                         { u"details"_s, details },
                                         { u"allWorkIsOvertime"_s, record.allWorkIsOvertime } });
        }
        const auto& settings = data.settings;
        const auto plan = legacy || settings.plan == PersonalPlan { } ? QJsonValue(QJsonValue::Undefined)
                                                                      : QJsonValue(settings.plan.toJson());
        const QJsonObject global { { u"schedule"_s, encodeSchedule(settings.schedule) },
                                   { u"mealSubsidyEnabled"_s, settings.mealSubsidyEnabled },
                                   { u"overtimeOffsetsMissingWork"_s, settings.overtimeOffsetsMissingWork },
                                   { u"targetOvertimeMinutes"_s, settings.targetOvertimeMinutes },
                                   { u"plan"_s, plan },
                                   { u"reminders"_s, data.reminders } };
        return { { u"backupVersion"_s, version },
                 { u"storageVersion"_s,
                   version == 1   ? 3
                   : version == 2 ? 4
                                  : AttendanceSettings::CurrentStorageVersion },
                 { u"settings"_s, global },
                 { u"records"_s, records } };
    }

    QString digest(const QJsonObject& object)
    {
        return QString::fromLatin1(
            QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256)
                .toHex());
    }

    bool valid(const Snapshot& snapshot)
    {
        const auto& settings = snapshot.settings;
        if (settings.requiresRepair || !WorkTimeCalculator::hasValidSchedule(settings.schedule) ||
            !settings.plan.valid() || settings.targetOvertimeMinutes < 0 || settings.targetOvertimeMinutes > 1440) {
            return false;
        }
        for (const auto& [date, record] : snapshot.records.asKeyValueRange()) {
            if (date.toString(Qt::ISODate).isEmpty() || !AttendanceRecords::validRecord(date, record)) {
                return false;
            }
        }
        return true;
    }

    ReadResult decode(QJsonObject root)
    {
        const int version = root[u"backupVersion"_s].toInt();
        const bool legacy = version == 1;
        if (version < 1 || version > 3 || root[u"storageVersion"_s].toInt() != version + 2) {
            return std::unexpected(u"无法识别备份格式或版本。"_s);
        }
        const auto checksum = root.take(u"sha256"_s).toString();
        if (checksum != digest(root)) {
            return std::unexpected(u"备份校验失败，文件可能已损坏。"_s);
        }
        Snapshot data;
        const auto global = root[u"settings"_s].toObject();
        data.settings.schedule = decodeSchedule(global[u"schedule"_s].toObject());
        data.settings.mealSubsidyEnabled = global[u"mealSubsidyEnabled"_s].toBool();
        data.settings.overtimeOffsetsMissingWork = global[u"overtimeOffsetsMissingWork"_s].toBool();
        data.settings.targetOvertimeMinutes = global[u"targetOvertimeMinutes"_s].toInt();
        data.reminders = global[u"reminders"_s].toBool();
        if (!legacy && global.contains(u"plan"_s)) {
            const auto plan = PersonalPlan::fromJson(global[u"plan"_s].toObject());
            if (!plan) {
                return std::unexpected(u"无效的作息模板或调休流水。"_s);
            }
            data.settings.plan = *plan;
        }
        const auto rows = root[u"records"_s].toArray();
        for (const auto& row : rows) {
            const auto item = row.toObject();
            const auto date = QDate::fromString(item[u"date"_s].toString(), Qt::ISODate);
            AttendanceRecord record;
            record.schedule = decodeSchedule(item[u"schedule"_s].toObject());
            record.arrivalTime = timeValue(item[u"arrival"_s]);
            record.departureTime = timeValue(item[u"departure"_s]);
            record.state = static_cast<RecordState>(item[u"state"_s].toInt());
            record.dayType = static_cast<DayType>(item[u"dayType"_s].toInt());
            record.nextDay = item[u"nextDay"_s].toBool();
            record.needAverageCal = item[u"needAverageCal"_s].toBool();
            record.allWorkIsOvertime = item[u"allWorkIsOvertime"_s].toBool();
            if (!legacy) {
                const auto details = DetailCodec::decode(item[u"details"_s].toObject());
                if (!details) {
                    return std::unexpected(u"备份中的考勤详情无效。"_s);
                }
                record.details = *details;
            }
            data.records.insert(date, record);
        }
        // Canonical round trip also rejects missing fields, implicit JSON conversions and duplicate dates.
        if (!valid(data) || (version < 3 && data.settings.plan.hasPolicy()) || encode(data, version) != root) {
            return std::unexpected(u"备份中的设置、日期或打卡记录无效。"_s);
        }
        return data;
    }

    bool apply(const QSettings& source, const Snapshot& from, const Snapshot& to)
    {
        // QSettings keeps its first error. Isolate each write attempt from verification and rollback.
        QSettings store =
            source.organizationName().isEmpty()
                ? QSettings(source.fileName(), source.format())
                : QSettings(source.format(), source.scope(), source.organizationName(), source.applicationName());
        store.setFallbacksEnabled(source.fallbacksEnabled());
        store.setAtomicSyncRequired(source.isAtomicSyncRequired());
        if (!source.group().isEmpty()) {
            store.beginGroup(source.group());
        }
        if (store.fileName() != source.fileName() || store.status() != QSettings::NoError) {
            return false;
        }
        for (const auto& [date, record] : to.records.asKeyValueRange()) {
            const auto previous = from.records.constFind(date);
            if ((previous == from.records.cend() || *previous != record) &&
                !AttendanceSettings::saveRecord(store, date, record)) {
                return false;
            }
        }
        if (from.settings != to.settings && !AttendanceSettings::saveGlobalSettings(store, to.settings)) {
            return false;
        }
        if (from.reminders != to.reminders) {
            store.setValue(RemindersKey, to.reminders);
            store.sync();
            if (store.status() != QSettings::NoError) {
                return false;
            }
        }
        for (auto it = from.records.cbegin(); it != from.records.cend(); ++it) {
            if (!to.records.contains(it.key()) && !AttendanceSettings::removeRecord(store, it.key())) {
                return false;
            }
        }
        return true;
    }

    bool rollback(QSettings& store, const Snapshot& local, const Snapshot& target)
    {
        // A failed first settings write may have staged a slot without publishing its selector.
        if (target.settings != local.settings && AttendanceSettings::loadGlobalSettings(store).requiresRepair) {
            if (!AttendanceSettings::canAutoRepairGlobalSettings(store) ||
                !AttendanceSettings::saveGlobalSettings(store, local.settings)) {
                return false;
            }
        }
        const auto current = capture(store);
        return current && apply(store, *current, local) && capture(store) == local;
    }
} // namespace

ReadResult AttendanceBackup::capture(QSettings& store)
{
    store.sync();
    Snapshot data;
    data.settings = AttendanceSettings::loadGlobalSettings(store);
    if (AttendanceSettings::hasNewerStorageVersion(store) || data.settings.requiresRepair) {
        return std::unexpected(u"本机数据版本过高或设置需要修复。"_s);
    }
    data.reminders = store.value(RemindersKey, false).toBool();
    QStringList unreadable;
    for (const auto& key : store.childGroups()) {
        const auto date = QDate::fromString(key, Qt::ISODate);
        if (!date.isValid() || key != date.toString(Qt::ISODate)) {
            continue;
        }
        const auto record = AttendanceSettings::loadRecord(store, date, data.settings.schedule);
        if (record) {
            data.records.insert(date, *record);
        }
        else if (record.error() != AttendanceSettings::RecordReadError::Missing) {
            unreadable.append(key);
        }
    }
    if (store.status() != QSettings::NoError) {
        return std::unexpected(u"无法读取本机数据。"_s);
    }
    if (!unreadable.isEmpty()) {
        return std::unexpected(
            u"共 %1 天无法读取，已保留原数据并停止操作。\n%2"_s.arg(unreadable.size()).arg(unreadable.join(u"、")));
    }
    return data;
}

ReadResult AttendanceBackup::read(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(file.errorString());
    }
    const auto bytes = file.read(MaxSize + 1);
    if (bytes.size() > MaxSize || file.error() != QFile::NoError) {
        return std::unexpected(u"文件读取失败或超过 64 MB。"_s);
    }
    return decode(QJsonDocument::fromJson(bytes).object());
}

Status AttendanceBackup::write(const QString& path, const Snapshot& data)
{
    if (!valid(data)) {
        return std::unexpected(u"本机数据异常，无法生成完整备份。"_s);
    }
    auto root = encode(data);
    root.insert(u"sha256"_s, digest(root));
    const auto bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxSize) {
        return std::unexpected(u"备份超过 64 MB。"_s);
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        return std::unexpected(file.errorString());
    }
    return { };
}

Preview AttendanceBackup::preview(const Snapshot& local, const Snapshot& incoming, const Selection& selection)
{
    const bool full = selection.mode == Mode::Full;
    Preview plan { full ? incoming : local };
    QSet<QDate> changedDates;
    for (const auto& [date, record] : incoming.records.asKeyValueRange()) {
        if (selection.mode == Mode::Range && (date < selection.first || date > selection.last)) {
            continue;
        }
        const auto current = local.records.constFind(date);
        if (current == local.records.cend()) {
            ++plan.added;
        }
        else if (*current != record && (full || selection.mode == Mode::Range ||
                                        (selection.mode == Mode::Selected && selection.overwrite.contains(date)))) {
            ++plan.replaced;
        }
        else {
            continue;
        }
        changedDates.insert(date);
        if (!full) {
            plan.result.records.insert(date, record);
        }
    }
    if (full) {
        plan.removed = static_cast<int>(local.records.size() + plan.added - incoming.records.size());
    }
    plan.overlaps = AttendanceStatistics::shiftOverlaps(plan.result.records, changedDates);
    return plan;
}

Status AttendanceBackup::restore(QSettings& store,
                                 const Snapshot& local,
                                 const Snapshot& target,
                                 const QString& safetyPath)
{
    if (!valid(target) || capture(store) != local) {
        return std::unexpected(u"恢复内容无效或本机数据已变化，请重新预览。"_s);
    }
    if (QFile::exists(safetyPath) || !write(safetyPath, local) || read(safetyPath) != local) {
        return std::unexpected(u"无法创建并校验恢复前备份，未修改本机数据。"_s);
    }
    if (!apply(store, local, target) || capture(store) != target) {
        const bool reverted = rollback(store, local, target);
        return std::unexpected(
            (reverted ? u"恢复失败，已回退。"_s : u"恢复中断，部分变更可能已写入。请从恢复前备份还原。"_s) + u"\n" +
            safetyPath);
    }
    return { };
}
