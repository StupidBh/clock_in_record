#include "Settings/AttendanceSettings.h"
#include "Attendance/WorkTimeCalculator.h"
#include "Settings/DetailCodec.h"
#include <QJsonDocument>
#include <QFile>

#include <QLatin1StringView>

#include <array>
#include <optional>
#include <vector>

using namespace Qt::StringLiterals;

namespace {
    constexpr auto ActiveSlotField = "activeSlot"_L1;
    constexpr auto CompletionField = "complete"_L1;
    constexpr auto SlotsGroup = "slots"_L1;
    constexpr auto StorageVersionKey = "metadata/storageVersion"_L1;
    constexpr auto RemindersKey = "tray/reminders"_L1;
    constexpr int SlotCount = 2;
    using AttendanceSettings::CurrentStorageVersion;

    struct ScheduleField
    {
        QLatin1StringView name;
        QTime WorkSchedule::* value;
    };

    constexpr std::array ScheduleFields {
        ScheduleField { .name = "workStart"_L1, .value = &WorkSchedule::workStartTime },
        ScheduleField { .name = "workEnd"_L1, .value = &WorkSchedule::workEndTime },
        ScheduleField { .name = "lunchStart"_L1, .value = &WorkSchedule::lunchBreakStart },
        ScheduleField { .name = "lunchEnd"_L1, .value = &WorkSchedule::lunchBreakEnd },
        ScheduleField { .name = "dinnerStart"_L1, .value = &WorkSchedule::dinnerBreakStart },
        ScheduleField { .name = "dinnerEnd"_L1, .value = &WorkSchedule::dinnerBreakEnd },
        ScheduleField { .name = "mealSubsidy"_L1, .value = &WorkSchedule::mealSubsidyTime },
    };

    QString recordGroup(const QDate& date)
    {
        return date.toString(Qt::ISODate);
    }

    QString groupKey(const QString& group, const QLatin1StringView name)
    {
        QString key = group;
        key += u'/';
        key += name;
        return key;
    }

    QString slotGroup(const QString& group, const int slot)
    {
        return u"%1/%2/%3"_s.arg(group, SlotsGroup).arg(slot);
    }

    QString activeSlotKey(const QString& group)
    {
        return groupKey(group, ActiveSlotField);
    }

    QString completionKey(const QString& group)
    {
        return groupKey(group, CompletionField);
    }

    bool syncSuccessfully(QSettings& settings)
    {
        settings.sync();
        return settings.status() == QSettings::NoError;
    }

    std::optional<bool> parseBool(const QVariant& value)
    {
        const QString text = value.toString();
        if (text == u"true" || text == u"1") {
            return true;
        }
        if (text == u"false" || text == u"0") {
            return false;
        }
        return std::nullopt;
    }

    QTime parseTime(const QVariant& value)
    {
        return QTime::fromString(value.toString(), u"hh:mm"_s);
    }

    void writeTime(QSettings& settings, const QString& key, const QTime& value)
    {
        settings.setValue(key, value.toString(u"hh:mm"_s));
    }

    void saveSchedule(QSettings& settings, const QString& group, const WorkSchedule& schedule)
    {
        for (const auto& [name, value] : ScheduleFields) {
            writeTime(settings, groupKey(group, name), schedule.*value);
        }
    }

    bool loadScheduleStrict(const QSettings& settings, const QString& group, WorkSchedule& schedule)
    {
        for (const auto& [name, value] : ScheduleFields) {
            const QString key = groupKey(group, name);
            if (!settings.contains(key)) {
                return false;
            }

            const QTime storedValue = parseTime(settings.value(key));
            if (!storedValue.isValid()) {
                return false;
            }
            schedule.*value = storedValue;
        }

        return WorkTimeCalculator::hasValidSchedule(schedule);
    }

    WorkSchedule loadLegacySchedule(const QSettings& settings, const QString& group, const WorkSchedule& fallback)
    {
        WorkSchedule schedule;
        if (loadScheduleStrict(settings, group, schedule)) {
            return schedule;
        }
        return fallback;
    }

    bool hasSlotData(const QSettings& settings, const QString& group)
    {
        if (settings.contains(activeSlotKey(group))) {
            return true;
        }
        // Even a single orphaned payload must prevent a punch from overwriting the slot.
        if (!settings.childGroups().contains(group, Qt::CaseInsensitive)) {
            return false;
        }
        const auto prefix = groupKey(group, SlotsGroup) + u'/';
        for (const auto& key : settings.allKeys()) {
            if (key.startsWith(prefix, Qt::CaseInsensitive)) {
                return true;
            }
        }
        return false;
    }

    std::optional<int> readActiveSlot(const QSettings& settings, const QString& group)
    {
        const QString key = activeSlotKey(group);
        if (!settings.contains(key)) {
            return std::nullopt;
        }

        bool ok = false;
        const int slot = settings.value(key).toInt(&ok);
        if (!ok || slot < 0 || slot >= SlotCount) {
            return std::nullopt;
        }
        return slot;
    }

    void writeRecordValues(QSettings& settings, const QString& group, const AttendanceRecord& record)
    {
        settings.setValue(groupKey(group, "needAverageCal"_L1), record.needAverageCal);
        settings.setValue(groupKey(group, "allWorkIsOvertime"_L1), record.allWorkIsOvertime);
        settings.setValue(groupKey(group, "dayType"_L1), static_cast<int>(record.dayType));
        settings.setValue(groupKey(group, "state"_L1), static_cast<int>(record.state));
        settings.setValue(groupKey(group, "nextDay"_L1), record.nextDay);
        if (record.details != DayDetails { }) {
            settings.setValue(groupKey(group, "extended"_L1), true);
            settings.setValue(groupKey(group, "details"_L1),
                              QJsonDocument(DetailCodec::encode(record.details)).toJson(QJsonDocument::Compact));
        }
        writeTime(settings, groupKey(group, "arrival"_L1), record.arrivalTime);
        writeTime(settings, groupKey(group, "departure"_L1), record.departureTime);
        saveSchedule(settings, group, record.schedule);
    }

    std::optional<AttendanceRecord>
        loadCommittedRecord(const QSettings& settings, const QString& storedGroup, const QDate& date)
    {
        const auto included = parseBool(settings.value(groupKey(storedGroup, "needAverageCal"_L1)));
        if (parseBool(settings.value(completionKey(storedGroup))) != true || !included) {
            return std::nullopt;
        }

        AttendanceRecord record;
        if (!loadScheduleStrict(settings, storedGroup, record.schedule)) {
            return std::nullopt;
        }

        record.needAverageCal = *included;
        record.arrivalTime = parseTime(settings.value(groupKey(storedGroup, "arrival"_L1)));
        record.departureTime = parseTime(settings.value(groupKey(storedGroup, "departure"_L1)));
        // Old slots have none of the three v3 fields. Partially written v3 metadata is never a legacy slot.
        const auto type = settings.value(groupKey(storedGroup, "dayType"_L1));
        const auto state = settings.value(groupKey(storedGroup, "state"_L1));
        const auto nextDay = settings.value(groupKey(storedGroup, "nextDay"_L1));
        const bool hasV3Fields = type.isValid() || state.isValid() || nextDay.isValid();
        const auto overtime = settings.value(groupKey(storedGroup, "allWorkIsOvertime"_L1));
        if (hasV3Fields || overtime.isValid()) {
            const auto allOvertime = parseBool(overtime);
            if (!allOvertime) {
                return std::nullopt;
            }
            record.allWorkIsOvertime = *allOvertime;
        }
        if (hasV3Fields) {
            bool typeOk = false, stateOk = false;
            record.dayType = static_cast<DayType>(type.toInt(&typeOk));
            record.state = static_cast<RecordState>(state.toInt(&stateOk));
            const auto overnight = parseBool(nextDay);
            if (!typeOk || !stateOk || !overnight) {
                return std::nullopt;
            }
            record.nextDay = *overnight;
        }
        const auto extended = settings.value(groupKey(storedGroup, "extended"_L1));
        const auto payload = settings.value(groupKey(storedGroup, "details"_L1));
        if (extended.isValid() || payload.isValid()) {
            const auto details = DetailCodec::decode(QJsonDocument::fromJson(payload.toByteArray()).object());
            if (!hasV3Fields || parseBool(extended) != true || !details) {
                return std::nullopt;
            }
            record.details = *details;
        }
        if (!AttendanceRecords::validRecord(date, record)) {
            return std::nullopt;
        }
        return record;
    }

    std::optional<AttendanceRecord> loadRecordSlot(const QSettings& settings, const QString& group, const int slot)
    {
        return loadCommittedRecord(settings, slotGroup(group, slot), QDate::fromString(group, Qt::ISODate));
    }

    std::optional<AttendanceSettings::GlobalSettings>
        loadGlobalSlot(const QSettings& settings, const QString& group, const int slot)
    {
        const QString storedGroup = slotGroup(group, slot);
        const auto meal = parseBool(settings.value(groupKey(storedGroup, "mealSubsidyEnabled"_L1)));
        const auto offset = parseBool(settings.value(groupKey(storedGroup, "overtimeOffsetsMissingWork"_L1)));
        if (parseBool(settings.value(completionKey(storedGroup))) != true || !meal || !offset) {
            return std::nullopt;
        }

        AttendanceSettings::GlobalSettings globalSettings;
        if (!loadScheduleStrict(settings, storedGroup, globalSettings.schedule)) {
            return std::nullopt;
        }

        globalSettings.mealSubsidyEnabled = *meal;
        globalSettings.overtimeOffsetsMissingWork = *offset;

        bool targetOk = false;
        globalSettings.targetOvertimeMinutes =
            settings.value(groupKey(storedGroup, "targetOvertimeMinutes"_L1)).toInt(&targetOk);
        if (!targetOk || globalSettings.targetOvertimeMinutes < 0 || globalSettings.targetOvertimeMinutes > 24 * 60) {
            return std::nullopt;
        }
        const auto payload = settings.value(groupKey(storedGroup, "plan"_L1));
        const auto extended = settings.value(groupKey(storedGroup, "extended"_L1));
        if (extended.isValid() || payload.isValid()) {
            const auto plan = PersonalPlan::fromJson(QJsonDocument::fromJson(payload.toByteArray()).object());
            if (parseBool(extended) != true || !plan) {
                return std::nullopt;
            }
            globalSettings.plan = *plan;
        }
        return globalSettings;
    }

    template<typename T>
    struct ReadableSlot
    {
        int index;
        T value;
    };

    template<typename T>
    std::optional<ReadableSlot<T>> findReadableSlot(const QSettings& settings,
                                                    const QString& group,
                                                    const std::optional<int> requested,
                                                    std::optional<T> (*load)(const QSettings&, const QString&, int))
    {
        static_assert(SlotCount == 2);
        const int first = requested.value_or(0);
        const auto value = load(settings, group, first);
        if (requested && value) {
            return ReadableSlot<T> { first, *value };
        }
        const auto other = load(settings, group, 1 - first);
        // Slot numbers alternate; without a selector neither is necessarily the newest.
        if (value && other && *value != *other) {
            return std::nullopt;
        }
        if (value) {
            return ReadableSlot<T> { first, *value };
        }
        if (other) {
            return ReadableSlot<T> { 1 - first, *other };
        }
        return std::nullopt;
    }

    template<typename T>
    int writableSlot(const QSettings& settings,
                     const QString& group,
                     std::optional<T> (*load)(const QSettings&, const QString&, int))
    {
        const auto readable = findReadableSlot(settings, group, readActiveSlot(settings, group), load);
        return readable ? 1 - readable->index : 0;
    }

    int stageRecord(QSettings& settings, const QString& group, const AttendanceRecord& record)
    {
        const int targetSlot = writableSlot(settings, group, loadRecordSlot);
        const QString targetGroup = slotGroup(group, targetSlot);
        settings.remove(targetGroup);
        writeRecordValues(settings, targetGroup, record);
        settings.setValue(completionKey(targetGroup), true);
        return targetSlot;
    }

    bool savePunch(QSettings& settings,
                   const QDate date,
                   const AttendanceRecord& record,
                   const AttendanceSettings::ConfirmOverlaps& confirm)
    {
        if (!AttendanceRecords::validRecord(date, record)) {
            return false;
        }
        const auto overlaps = AttendanceSettings::overlapsForChanges(settings, { { date, record } });
        if (!overlaps.isEmpty() && (!confirm || !confirm(overlaps))) {
            return false;
        }
        return AttendanceSettings::saveRecord(settings, date, record);
    }
} // namespace

namespace AttendanceSettings {
    bool hasNewerStorageVersion(const QSettings& settings)
    {
        return settings.value(StorageVersionKey).toLongLong() > CurrentStorageVersion;
    }

    GlobalSettings loadGlobalSettings(const QSettings& settings)
    {
        const QString settingsGroup = u"settings"_s;
        if (hasSlotData(settings, settingsGroup)) {
            const std::optional<int> requestedSlot = readActiveSlot(settings, settingsGroup);
            if (auto readable = findReadableSlot(settings, settingsGroup, requestedSlot, loadGlobalSlot)) {
                readable->value.requiresRepair = requestedSlot != readable->index;
                return readable->value;
            }

            GlobalSettings defaults;
            defaults.requiresRepair = true;
            return defaults;
        }

        GlobalSettings globalSettings;
        if (settings.contains(completionKey(settingsGroup)) &&
            parseBool(settings.value(completionKey(settingsGroup))) != true) {
            globalSettings.requiresRepair = true;
            return globalSettings;
        }

        const WorkSchedule defaults;
        WorkSchedule legacySchedule = defaults;
        bool hasAnyScheduleField = false;
        bool hasMissingOrInvalidField = false;
        for (const auto& [name, value] : ScheduleFields) {
            const QString key = groupKey(settingsGroup, name);
            if (!settings.contains(key)) {
                continue;
            }

            hasAnyScheduleField = true;
            const QTime storedValue = parseTime(settings.value(key));
            if (!storedValue.isValid()) {
                hasMissingOrInvalidField = true;
                continue;
            }
            legacySchedule.*value = storedValue;
        }

        if (hasAnyScheduleField) {
            for (const auto& [name, value] : ScheduleFields) {
                if (!settings.contains(groupKey(settingsGroup, name))) {
                    hasMissingOrInvalidField = true;
                }
            }
        }

        if (!WorkTimeCalculator::hasValidSchedule(legacySchedule)) {
            legacySchedule = defaults;
            hasMissingOrInvalidField = true;
        }
        globalSettings.schedule = legacySchedule;
        globalSettings.requiresRepair = hasMissingOrInvalidField;

        const auto meal = parseBool(settings.value(groupKey(settingsGroup, "mealSubsidyEnabled"_L1), true));
        const auto offset = parseBool(settings.value(groupKey(settingsGroup, "overtimeOffsetsMissingWork"_L1), false));
        globalSettings.mealSubsidyEnabled = meal.value_or(true);
        globalSettings.overtimeOffsetsMissingWork = offset.value_or(false);
        globalSettings.requiresRepair |= !meal || !offset;

        bool targetOk = false;
        globalSettings.targetOvertimeMinutes =
            settings.value(groupKey(settingsGroup, "targetOvertimeMinutes"_L1), 150).toInt(&targetOk);
        if (!targetOk || globalSettings.targetOvertimeMinutes < 0 || globalSettings.targetOvertimeMinutes > 24 * 60) {
            globalSettings.targetOvertimeMinutes = 150;
            globalSettings.requiresRepair = true;
        }
        return globalSettings;
    }

    bool canAutoRepairGlobalSettings(const QSettings& settings)
    {
        const QString group = u"settings"_s;
        return !hasSlotData(settings, group) ||
               findReadableSlot(settings, group, readActiveSlot(settings, group), loadGlobalSlot).has_value();
    }

    QMap<int, GlobalSettings> recoveryChoices(const QSettings& settings)
    {
        QMap<int, GlobalSettings> choices;
        for (int slot = 0; slot < SlotCount; ++slot) {
            if (auto candidate = loadGlobalSlot(settings, u"settings"_s, slot)) {
                choices.insert(slot, *candidate);
            }
        }
        return choices;
    }

    bool recoverSettings(QSettings& settings, const int selected, const QString& safetyFile)
    {
        settings.sync();
        if (settings.status() != QSettings::NoError || hasNewerStorageVersion(settings) ||
            canAutoRepairGlobalSettings(settings) || safetyFile.isEmpty() || QFile::exists(safetyFile)) {
            return false;
        }
        const auto choices = recoveryChoices(settings);
        if (!choices.contains(selected) && !(choices.isEmpty() && selected == -1)) {
            return false;
        }
        QSettings copy(safetyFile, QSettings::IniFormat);
        for (const auto& key : settings.allKeys()) {
            if (key.startsWith(u"settings/", Qt::CaseInsensitive)) {
                copy.setValue(key, settings.value(key));
            }
        }
        if (!syncSuccessfully(copy) || copy.allKeys().isEmpty() || settings.status() != QSettings::NoError) {
            return false;
        }
        if (selected == -1) {
            settings.remove(u"settings"_s);
        }
        else {
            settings.setValue(activeSlotKey(u"settings"_s), selected);
        }
        return syncSuccessfully(settings) && loadGlobalSettings(settings) == choices.value(selected);
    }

    bool saveGlobalSettings(QSettings& settings, const GlobalSettings& globalSettings)
    {
        if (hasNewerStorageVersion(settings) || !canAutoRepairGlobalSettings(settings) ||
            !WorkTimeCalculator::hasValidSchedule(globalSettings.schedule) || !globalSettings.plan.valid() ||
            globalSettings.targetOvertimeMinutes < 0 || globalSettings.targetOvertimeMinutes > 24 * 60) {
            return false;
        }

        const bool extended = globalSettings.plan != PersonalPlan { };
        if (extended && !migrateLegacyRecords(settings, loadGlobalSettings(settings).schedule)) {
            return false;
        }
        const QString settingsGroup = u"settings"_s;
        const int targetSlot = writableSlot(settings, settingsGroup, loadGlobalSlot);
        const QString targetGroup = slotGroup(settingsGroup, targetSlot);
        settings.remove(targetGroup);
        saveSchedule(settings, targetGroup, globalSettings.schedule);
        settings.setValue(groupKey(targetGroup, "mealSubsidyEnabled"_L1), globalSettings.mealSubsidyEnabled);
        settings.setValue(groupKey(targetGroup, "overtimeOffsetsMissingWork"_L1),
                          globalSettings.overtimeOffsetsMissingWork);
        settings.setValue(groupKey(targetGroup, "targetOvertimeMinutes"_L1), globalSettings.targetOvertimeMinutes);
        if (extended) {
            settings.setValue(groupKey(targetGroup, "extended"_L1), true);
            settings.setValue(groupKey(targetGroup, "plan"_L1),
                              QJsonDocument(globalSettings.plan.toJson()).toJson(QJsonDocument::Compact));
        }
        settings.setValue(completionKey(targetGroup), true);
        if (!syncSuccessfully(settings) || !loadGlobalSlot(settings, settingsGroup, targetSlot)) {
            return false;
        }

        settings.setValue(activeSlotKey(settingsGroup), targetSlot);
        return syncSuccessfully(settings);
    }

    bool remindersEnabled(const QSettings& settings)
    {
        return settings.value(RemindersKey, false).toBool();
    }

    bool saveReminders(QSettings& settings, const bool enabled)
    {
        if (hasNewerStorageVersion(settings)) {
            return false;
        }
        settings.setValue(RemindersKey, enabled);
        return syncSuccessfully(settings);
    }

    RecordRange loadAll(const QSettings& settings, const WorkSchedule& fallback)
    {
        return loadRange(settings, QDate(1, 1, 1), QDate(9999, 12, 31), fallback);
    }

    RecordRange loadRange(const QSettings& settings,
                          const QDate first,
                          const QDate last,
                          const WorkSchedule& fallback,
                          const QDate exclude)
    {
        RecordRange range;
        if (!first.isValid() || !last.isValid() || first > last) {
            return range;
        }
        // Iterate stored groups, not every possible date when searching or backing up all years.
        for (const auto& group : settings.childGroups()) {
            const auto date = QDate::fromString(group, Qt::ISODate);
            if (!date.isValid() || date < first || date > last || date == exclude || recordGroup(date) != group) {
                continue;
            }
            const auto record = loadRecord(settings, date, fallback);
            if (record) {
                range.records.insert(date, *record);
            }
            else if (record.error() == RecordReadError::Corrupt) {
                range.corruptDates.insert(date);
            }
        }
        return range;
    }

    RecordRange
        loadMonth(const QSettings& settings, const QDate month, const WorkSchedule& fallback, const QDate exclude)
    {
        const QDate first(month.year(), month.month(), 1);
        return loadRange(settings, first, first.addDays(first.daysInMonth() - 1), fallback, exclude);
    }

    QList<ShiftOverlap> overlapsForChanges(const QSettings& settings, const QMap<QDate, AttendanceRecord>& changes)
    {
        auto records = changes;
        QSet<QDate> changedDates;
        for (const auto& [date, record] : changes.asKeyValueRange()) {
            changedDates.insert(date);
            for (const auto& adjacent : { date.addDays(-1), date.addDays(1) }) {
                if (!records.contains(adjacent)) {
                    if (const auto neighbor = loadRecord(settings, adjacent, record.schedule)) {
                        records.insert(adjacent, *neighbor);
                    }
                }
            }
        }
        return AttendanceStatistics::shiftOverlaps(records, changedDates);
    }

    bool punchIn(QSettings& settings,
                 const QDateTime& now,
                 const WorkSchedule& schedule,
                 const ConfirmOverlaps& confirm,
                 const ShiftCycle& cycle)
    {
        if (!now.isValid()) {
            return false;
        }
        const auto date = now.date();
        const auto existing = loadRecord(settings, date, schedule);
        if (existing ? (existing->state != RecordState::Marker || existing->dayType == DayType::Leave)
                     : existing.error() != RecordReadError::Missing) {
            return false;
        }
        auto record = AttendanceRecords::planned(date, schedule, cycle, existing ? &*existing : nullptr);
        record.state = RecordState::Pending;
        record.arrivalTime = QTime(now.time().hour(), now.time().minute());
        record.departureTime = { };
        return savePunch(settings, date, record, confirm);
    }

    bool resume(QSettings& settings, const QDateTime& now, const ConfirmOverlaps& confirm)
    {
        auto record = loadRecord(settings, now.date(), { });
        if (!now.isValid() || !record || record->state != RecordState::Complete || record->nextDay) {
            return false;
        }
        record->details.gaps.append({ .start = record->departureTime.msecsSinceStartOfDay() / 60000,
                                      .end = now.time().msecsSinceStartOfDay() / 60000 });
        record->departureTime = { };
        record->state = RecordState::Pending;
        return savePunch(settings, now.date(), *record, confirm);
    }

    bool punchOut(QSettings& settings, const QDate date, const QDateTime& now, const ConfirmOverlaps& confirm)
    {
        auto record = loadRecord(settings, date, { });
        const auto days = date.daysTo(now.date());
        if (!now.isValid() || !record || record->state != RecordState::Pending || days < 0 || days > 1) {
            return false;
        }
        record->state = RecordState::Complete;
        record->nextDay = days == 1;
        record->departureTime = QTime(now.time().hour(), now.time().minute());
        return savePunch(settings, date, *record, confirm);
    }

    RecordReadResult loadRecord(const QSettings& settings, const QDate& date, const WorkSchedule& scheduleFallback)
    {
        const QString group = recordGroup(date);
        if (group.isEmpty()) {
            return std::unexpected(RecordReadError::UnsupportedDate);
        }
        if (hasSlotData(settings, group)) {
            if (const auto readable =
                    findReadableSlot(settings, group, readActiveSlot(settings, group), loadRecordSlot)) {
                return readable->value;
            }
            return std::unexpected(RecordReadError::Corrupt);
        }
        if (settings.contains(completionKey(group))) {
            if (const auto record = loadCommittedRecord(settings, group, date)) {
                return *record;
            }
            return std::unexpected(RecordReadError::Corrupt);
        }

        const auto arrivalValue = settings.value(groupKey(group, "arrival"_L1));
        const auto departureValue = settings.value(groupKey(group, "departure"_L1));
        if (!arrivalValue.isValid() && !departureValue.isValid()) {
            return std::unexpected(RecordReadError::Missing);
        }
        const QTime arrival = parseTime(arrivalValue);
        const QTime departure = parseTime(departureValue);
        if (!arrival.isValid() || !departure.isValid() || arrival >= departure) {
            return std::unexpected(RecordReadError::Corrupt);
        }
        AttendanceRecord record { .schedule = loadLegacySchedule(settings, group, scheduleFallback) };
        const auto included =
            parseBool(settings.value(groupKey(group, "needAverageCal"_L1),
                                     AttendanceRecords::createRecord(date, scheduleFallback).needAverageCal));
        if (!included || !WorkTimeCalculator::hasValidSchedule(record.schedule)) {
            return std::unexpected(RecordReadError::Corrupt);
        }
        record.needAverageCal = *included;
        record.arrivalTime = arrival;
        record.departureTime = departure;
        return record;
    }

    bool saveRecord(QSettings& settings, const QDate& date, const AttendanceRecord& record)
    {
        if (hasNewerStorageVersion(settings)) {
            return false;
        }
        const auto existing = loadRecord(settings, date, record.schedule);
        if ((!existing && existing.error() != RecordReadError::Missing) ||
            !AttendanceRecords::validRecord(date, record)) {
            return false;
        }

        // Publish the version before any record an older client would misinterpret.
        if ((record.allWorkIsOvertime || record.state != RecordState::Complete ||
             record.dayType != DayType::Automatic || record.nextDay || record.details != DayDetails { }) &&
            settings.value(StorageVersionKey).toInt() != CurrentStorageVersion &&
            !migrateLegacyRecords(settings, loadGlobalSettings(settings).schedule)) {
            return false;
        }

        const QString group = recordGroup(date);
        const int targetSlot = stageRecord(settings, group, record);
        if (!syncSuccessfully(settings) || !loadRecordSlot(settings, group, targetSlot)) {
            return false;
        }

        settings.setValue(activeSlotKey(group), targetSlot);
        return syncSuccessfully(settings);
    }

    bool removeRecord(QSettings& settings, const QDate& date)
    {
        const QString group = recordGroup(date);
        if (group.isEmpty() || hasNewerStorageVersion(settings)) {
            return false;
        }

        settings.remove(group);
        return syncSuccessfully(settings);
    }

    bool migrateLegacyRecords(QSettings& settings, const WorkSchedule& currentSchedule)
    {
        if (hasNewerStorageVersion(settings) || !WorkTimeCalculator::hasValidSchedule(currentSchedule)) {
            return false;
        }

        bool versionOk = false;
        const int storedVersion = settings.value(StorageVersionKey).toInt(&versionOk);
        if (versionOk && storedVersion == CurrentStorageVersion) {
            return true;
        }
        if (versionOk && storedVersion >= 1 && storedVersion < CurrentStorageVersion) {
            // Existing slots need no rewrite; new profile fields are optional.
            settings.setValue(StorageVersionKey, CurrentStorageVersion);
            return syncSuccessfully(settings);
        }

        if (!canAutoRepairGlobalSettings(settings)) {
            return false;
        }

        struct StagedRecord
        {
            QString group;
            int slot;
        };

        std::vector<StagedRecord> stagedRecords;
        for (const QString& group : settings.childGroups()) {
            const QDate date = QDate::fromString(group, Qt::ISODate);
            if (!date.isValid() || recordGroup(date) != group || hasSlotData(settings, group)) {
                continue;
            }

            auto record = loadRecord(settings, date, currentSchedule);
            if (!record && parseBool(settings.value(completionKey(group))) == false) {
                // An interrupted legacy write can still have a complete attendance range.
                AttendanceRecord recovered = AttendanceRecords::createRecord(date, currentSchedule);
                recovered.arrivalTime = parseTime(settings.value(groupKey(group, "arrival"_L1)));
                recovered.departureTime = parseTime(settings.value(groupKey(group, "departure"_L1)));
                const auto included =
                    parseBool(settings.value(groupKey(group, "needAverageCal"_L1), recovered.needAverageCal));
                if (included && WorkTimeCalculator::hasValidAttendanceRange(recovered)) {
                    recovered.needAverageCal = *included;
                    record = recovered;
                }
            }
            // Leave unreadable dates intact and visible as corrupt without blocking unrelated punches.
            if (record) {
                stagedRecords.push_back({ .group = group, .slot = stageRecord(settings, group, *record) });
            }
        }

        if (!stagedRecords.empty()) {
            if (!syncSuccessfully(settings)) {
                return false;
            }

            for (const auto& staged : stagedRecords) {
                if (!loadRecordSlot(settings, staged.group, staged.slot)) {
                    return false;
                }
            }
            for (const auto& staged : stagedRecords) {
                settings.setValue(activeSlotKey(staged.group), staged.slot);
            }
            if (!syncSuccessfully(settings)) {
                return false;
            }
        }

        settings.setValue(StorageVersionKey, CurrentStorageVersion);
        return syncSuccessfully(settings);
    }
} // namespace AttendanceSettings
