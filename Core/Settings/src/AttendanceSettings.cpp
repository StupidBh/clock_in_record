#include "Settings/AttendanceSettings.h"
#include "Attendance/WorkTimeCalculator.h"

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
    constexpr int SlotCount = 2;
    constexpr int CurrentStorageVersion = 2;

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
        writeTime(settings, groupKey(group, "arrival"_L1), record.arrivalTime);
        writeTime(settings, groupKey(group, "departure"_L1), record.departureTime);
        saveSchedule(settings, group, record.schedule);
    }

    std::optional<AttendanceRecord>
        loadCommittedRecord(const QSettings& settings, const QString& storedGroup, const QDate& date)
    {
        const auto included = parseBool(settings.value(groupKey(storedGroup, "needAverageCal"_L1)));
        const auto allOvertime = parseBool(settings.value(groupKey(storedGroup, "allWorkIsOvertime"_L1), false));
        if (parseBool(settings.value(completionKey(storedGroup))) != true || !included || !allOvertime ||
            (*allOvertime && !isWeekend(date))) {
            return std::nullopt;
        }

        AttendanceRecord record;
        if (!loadScheduleStrict(settings, storedGroup, record.schedule)) {
            return std::nullopt;
        }

        record.needAverageCal = *included;
        record.allWorkIsOvertime = *allOvertime;
        record.arrivalTime = parseTime(settings.value(groupKey(storedGroup, "arrival"_L1)));
        record.departureTime = parseTime(settings.value(groupKey(storedGroup, "departure"_L1)));
        if (!WorkTimeCalculator::hasValidAttendanceRange(record)) {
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
                                                    std::optional<int> requested,
                                                    std::optional<T> (*load)(const QSettings&, const QString&, int))
    {
        static_assert(SlotCount == 2);
        const int first = requested.value_or(0);
        for (const int index : std::array { first, 1 - first }) {
            if (auto value = load(settings, group, index)) {
                return ReadableSlot<T> { .index = index, .value = *value };
            }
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
} // namespace

namespace AttendanceSettings {
    bool hasNewerStorageVersion(const QSettings& settings)
    {
        return settings.value(StorageVersionKey).toLongLong() > CurrentStorageVersion;
    }

    GlobalSettings loadGlobalSettings(const QSettings& settings)
    {
        const QString settingsGroup = u"settings"_s;
        if (settings.contains(activeSlotKey(settingsGroup))) {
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

    bool saveGlobalSettings(QSettings& settings, const GlobalSettings& globalSettings)
    {
        if (hasNewerStorageVersion(settings) || !WorkTimeCalculator::hasValidSchedule(globalSettings.schedule) ||
            globalSettings.targetOvertimeMinutes < 0 || globalSettings.targetOvertimeMinutes > 24 * 60) {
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
        settings.setValue(completionKey(targetGroup), true);
        if (!syncSuccessfully(settings) || !loadGlobalSlot(settings, settingsGroup, targetSlot)) {
            return false;
        }

        settings.setValue(activeSlotKey(settingsGroup), targetSlot);
        return syncSuccessfully(settings);
    }

    bool hasRecord(const QSettings& settings, const QDate& date)
    {
        return loadRecord(settings, date, { }).has_value();
    }

    AttendanceRecord createRecord(const QDate& date, const WorkSchedule& schedule)
    {
        AttendanceRecord record { .schedule = schedule };
        record.arrivalTime = schedule.workStartTime;
        record.departureTime = schedule.workEndTime;
        record.needAverageCal = !isWeekend(date);
        return record;
    }

    RecordReadResult loadRecord(const QSettings& settings, const QDate& date, const WorkSchedule& scheduleFallback)
    {
        const QString group = recordGroup(date);
        if (group.isEmpty()) {
            return std::unexpected(RecordReadError::UnsupportedDate);
        }
        if (settings.contains(activeSlotKey(group))) {
            if (const auto readable =
                    findReadableSlot(settings, group, readActiveSlot(settings, group), loadRecordSlot)) {
                return readable->value;
            }
            return std::unexpected(RecordReadError::Corrupt);
        }
        if (settings.contains(completionKey(group))) {
            if (parseBool(settings.value(completionKey(group))) == false) {
                return std::unexpected(RecordReadError::Missing);
            }
            if (const auto record = loadCommittedRecord(settings, group, date)) {
                return *record;
            }
            return std::unexpected(RecordReadError::Corrupt);
        }

        const QTime arrival = parseTime(settings.value(groupKey(group, "arrival"_L1)));
        const QTime departure = parseTime(settings.value(groupKey(group, "departure"_L1)));
        if (!arrival.isValid() || !departure.isValid() || arrival >= departure) {
            return std::unexpected(RecordReadError::Missing);
        }
        AttendanceRecord record { .schedule = loadLegacySchedule(settings, group, scheduleFallback) };
        const auto included = parseBool(
            settings.value(groupKey(group, "needAverageCal"_L1), createRecord(date, scheduleFallback).needAverageCal));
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
            !WorkTimeCalculator::hasValidAttendanceRange(record) ||
            !WorkTimeCalculator::hasValidSchedule(record.schedule) || (record.allWorkIsOvertime && !isWeekend(date))) {
            return false;
        }

        // Older clients must see the new storage version before a weekend override becomes visible.
        if (record.allWorkIsOvertime && settings.value(StorageVersionKey).toInt() != CurrentStorageVersion &&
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
        if (versionOk && storedVersion == 1) {
            // Version 1 slots have no weekend override and are readable without a rewrite.
            settings.setValue(StorageVersionKey, CurrentStorageVersion);
            return syncSuccessfully(settings);
        }

        struct StagedRecord
        {
            QString group;
            int slot;
        };

        bool success = true;
        std::vector<StagedRecord> stagedRecords;
        for (const QString& group : settings.childGroups()) {
            const QDate date = QDate::fromString(group, Qt::ISODate);
            if (!date.isValid() || recordGroup(date) != group || settings.contains(activeSlotKey(group))) {
                continue;
            }

            auto record = loadRecord(settings, date, currentSchedule);
            if (!record && parseBool(settings.value(completionKey(group))) == false) {
                // An interrupted legacy write can still have a complete attendance range.
                AttendanceRecord recovered = createRecord(date, currentSchedule);
                recovered.arrivalTime = parseTime(settings.value(groupKey(group, "arrival"_L1)));
                recovered.departureTime = parseTime(settings.value(groupKey(group, "departure"_L1)));
                const auto included =
                    parseBool(settings.value(groupKey(group, "needAverageCal"_L1), recovered.needAverageCal));
                if (!included) {
                    success = false;
                }
                else if (WorkTimeCalculator::hasValidAttendanceRange(recovered)) {
                    recovered.needAverageCal = *included;
                    record = recovered;
                }
            }
            if (!record) {
                if (record.error() == RecordReadError::Corrupt) {
                    success = false;
                }
                continue;
            }

            stagedRecords.push_back({ .group = group, .slot = stageRecord(settings, group, *record) });
        }

        if (!stagedRecords.empty()) {
            if (!syncSuccessfully(settings)) {
                return false;
            }

            std::vector<StagedRecord> verifiedRecords;
            verifiedRecords.reserve(stagedRecords.size());
            for (const StagedRecord& stagedRecord : stagedRecords) {
                if (loadRecordSlot(settings, stagedRecord.group, stagedRecord.slot)) {
                    verifiedRecords.push_back(stagedRecord);
                }
                else {
                    success = false;
                }
            }

            for (const StagedRecord& verifiedRecord : verifiedRecords) {
                settings.setValue(activeSlotKey(verifiedRecord.group), verifiedRecord.slot);
            }
            if (!verifiedRecords.empty() && !syncSuccessfully(settings)) {
                return false;
            }
        }

        if (!success) {
            return false;
        }

        settings.setValue(StorageVersionKey, CurrentStorageVersion);
        return syncSuccessfully(settings);
    }
} // namespace AttendanceSettings
