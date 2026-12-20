#include "Settings/AttendanceBackup.h"
#include "Settings/AttendanceSettings.h"
#include "TestSupport.h"

#include <QJsonDocument>

using namespace Qt::StringLiterals;
using namespace TestSupport;

namespace {
    QString activeSlotGroup(const QSettings& settings, const QString& group)
    {
        bool ok = false;
        const int slot = settings.value(group + u"/activeSlot"_s).toInt(&ok);
        return ok ? u"%1/slots/%2"_s.arg(group).arg(slot) : QString();
    }

    void writeLegacySchedule(QSettings& settings, const QString& group, const WorkSchedule& schedule)
    {
        settings.setValue(group + u"/workStart"_s, schedule.workStartTime.toString(u"hh:mm"_s));
        settings.setValue(group + u"/workEnd"_s, schedule.workEndTime.toString(u"hh:mm"_s));
        settings.setValue(group + u"/lunchStart"_s, schedule.lunchBreakStart.toString(u"hh:mm"_s));
        settings.setValue(group + u"/lunchEnd"_s, schedule.lunchBreakEnd.toString(u"hh:mm"_s));
        settings.setValue(group + u"/dinnerStart"_s, schedule.dinnerBreakStart.toString(u"hh:mm"_s));
        settings.setValue(group + u"/dinnerEnd"_s, schedule.dinnerBreakEnd.toString(u"hh:mm"_s));
        settings.setValue(group + u"/mealSubsidy"_s, schedule.mealSubsidyTime.toString(u"hh:mm"_s));
    }

    void testSettingsStorage()
    {
        QSettings settings;
        settings.clear();

        AttendanceSettings::GlobalSettings globalSettings;
        globalSettings.schedule.workStartTime = QTime(8, 30);
        globalSettings.mealSubsidyEnabled = false;
        globalSettings.overtimeOffsetsMissingWork = true;
        globalSettings.targetOvertimeMinutes = 90;
        expectTrue("global settings save", AttendanceSettings::saveGlobalSettings(settings, globalSettings));

        const auto loadedGlobalSettings = AttendanceSettings::loadGlobalSettings(settings);
        expectTrue("global schedule round trip", loadedGlobalSettings.schedule.workStartTime == QTime(8, 30));
        expectFalse("meal subsidy round trip", loadedGlobalSettings.mealSubsidyEnabled);
        expectTrue("offset round trip", loadedGlobalSettings.overtimeOffsetsMissingWork);
        expectEqual("target round trip", loadedGlobalSettings.targetOvertimeMinutes, 90);

        const QDate weekday(2026, 8, 10);
        AttendanceRecord record = AttendanceRecords::createRecord(weekday, loadedGlobalSettings.schedule);
        record.arrivalTime = QTime(8, 15);
        record.departureTime = QTime(19, 30);
        expectTrue("record save", AttendanceSettings::saveRecord(settings, weekday, record));
        const QString weekdayGroup = weekday.toString(Qt::ISODate);
        expectTrue("record active slot", !activeSlotGroup(settings, weekdayGroup).isEmpty());
        expectTrue("record completion marker",
                   settings.value(activeSlotGroup(settings, weekdayGroup) + u"/complete"_s).toBool());

        const auto loadedRecord = AttendanceSettings::loadRecord(settings, weekday, loadedGlobalSettings.schedule);
        expectTrue("record round trip exists", loadedRecord.has_value());
        if (loadedRecord) {
            expectTrue("record arrival round trip", loadedRecord->arrivalTime == record.arrivalTime);
            expectTrue("record departure round trip", loadedRecord->departureTime == record.departureTime);
            expectTrue("record schedule round trip",
                       loadedRecord->schedule.workStartTime == record.schedule.workStartTime);
        }

        expectTrue("record removal", AttendanceSettings::removeRecord(settings, weekday));
        expectTrue("record removed",
                   AttendanceSettings::loadRecord(QSettings { }, weekday, { }) ==
                       std::unexpected(AttendanceSettings::RecordReadError::Missing));

        const QDate legacyDate(2026, 8, 11);
        const QString legacyGroup = legacyDate.toString(Qt::ISODate);
        settings.setValue(legacyGroup + u"/arrival"_s, u"09:00"_s);
        settings.setValue(legacyGroup + u"/departure"_s, u"18:00"_s);

        const QDate interruptedDate(2026, 8, 12);
        const QString interruptedGroup = interruptedDate.toString(Qt::ISODate);
        settings.setValue(interruptedGroup + u"/arrival"_s, u"09:30"_s);
        settings.setValue(interruptedGroup + u"/departure"_s, u"18:30"_s);
        settings.setValue(interruptedGroup + u"/complete"_s, false);
        settings.setValue(interruptedGroup + u"/workStart"_s, u"23:00"_s);
        settings.setValue(interruptedGroup + u"/workEnd"_s, u"08:00"_s);

        expectTrue("legacy records migrate as one batch",
                   AttendanceSettings::migrateLegacyRecords(settings, loadedGlobalSettings.schedule));
        expectTrue("legacy schedule migrated",
                   settings.contains(activeSlotGroup(settings, legacyGroup) + u"/workStart"_s));
        expectTrue("legacy migration completion marker",
                   settings.value(activeSlotGroup(settings, legacyGroup) + u"/complete"_s).toBool());
        expectTrue("interrupted record completion marker",
                   settings.value(activeSlotGroup(settings, interruptedGroup) + u"/complete"_s).toBool());
        expectEqual("record storage version",
                    settings.value(u"metadata/storageVersion"_s).toInt(),
                    AttendanceSettings::CurrentStorageVersion);
        const auto migratedInterruptedRecord =
            AttendanceSettings::loadRecord(settings, interruptedDate, loadedGlobalSettings.schedule);
        expectTrue("interrupted record loads after migration", migratedInterruptedRecord.has_value());
        if (migratedInterruptedRecord) {
            expectTrue("interrupted record uses fallback schedule",
                       migratedInterruptedRecord->schedule.workStartTime ==
                           loadedGlobalSettings.schedule.workStartTime);
        }

        WorkSchedule changedSchedule = loadedGlobalSettings.schedule;
        changedSchedule.workStartTime = QTime(7, 45);
        expectTrue("repeat migration succeeds", AttendanceSettings::migrateLegacyRecords(settings, changedSchedule));
        const auto migratedLegacyRecord = AttendanceSettings::loadRecord(settings, legacyDate, changedSchedule);
        expectTrue("migrated legacy record still loads", migratedLegacyRecord.has_value());
        if (migratedLegacyRecord) {
            expectTrue("repeat migration preserves schedule snapshot",
                       migratedLegacyRecord->schedule.workStartTime == loadedGlobalSettings.schedule.workStartTime);
        }

        settings.clear();
    }

    void testVersionedRecoveryAndStrictSnapshots()
    {
        QSettings settings;
        settings.clear();

        AttendanceSettings::GlobalSettings firstGlobalSettings;
        firstGlobalSettings.schedule.workStartTime = QTime(8, 30);
        expectTrue("first versioned global save",
                   AttendanceSettings::saveGlobalSettings(settings, firstGlobalSettings));

        AttendanceSettings::GlobalSettings secondGlobalSettings = firstGlobalSettings;
        secondGlobalSettings.schedule.workStartTime = QTime(8, 0);
        expectTrue("second versioned global save",
                   AttendanceSettings::saveGlobalSettings(settings, secondGlobalSettings));

        const QString activeGlobalGroup = activeSlotGroup(settings, u"settings"_s);
        settings.setValue(activeGlobalGroup + u"/workStart"_s, u"invalid"_s);
        settings.sync();

        const AttendanceSettings::GlobalSettings recoveredGlobalSettings =
            AttendanceSettings::loadGlobalSettings(settings);
        expectTrue("corrupt global slot requires repair", recoveredGlobalSettings.requiresRepair);
        expectTrue("corrupt global slot recovers previous schedule",
                   recoveredGlobalSettings.schedule.workStartTime == firstGlobalSettings.schedule.workStartTime);
        expectTrue("save after global slot recovery",
                   AttendanceSettings::saveGlobalSettings(settings, secondGlobalSettings));
        expectTrue("reuse corrupt global slot", activeSlotGroup(settings, u"settings"_s) == activeGlobalGroup);

        const QDate recordDate(2026, 8, 17);
        AttendanceRecord firstRecord = AttendanceRecords::createRecord(recordDate, firstGlobalSettings.schedule);
        firstRecord.arrivalTime = QTime(8, 0);
        expectTrue("first versioned record save", AttendanceSettings::saveRecord(settings, recordDate, firstRecord));

        AttendanceRecord secondRecord = firstRecord;
        secondRecord.arrivalTime = QTime(8, 15);
        expectTrue("second versioned record save", AttendanceSettings::saveRecord(settings, recordDate, secondRecord));

        const QString recordGroup = recordDate.toString(Qt::ISODate);
        const QString corruptRecordSlot = activeSlotGroup(settings, recordGroup);
        settings.setValue(activeSlotGroup(settings, recordGroup) + u"/workStart"_s, u"invalid"_s);
        settings.sync();

        WorkSchedule unrelatedFallback;
        unrelatedFallback.workStartTime = QTime(7, 0);
        const auto recoveredRecord = AttendanceSettings::loadRecord(settings, recordDate, unrelatedFallback);
        expectTrue("corrupt record slot recovers previous record", recoveredRecord.has_value());
        if (recoveredRecord) {
            expectTrue("record recovery preserves previous arrival",
                       recoveredRecord->arrivalTime == firstRecord.arrivalTime);
            expectTrue("record recovery avoids current fallback",
                       recoveredRecord->schedule.workStartTime == firstRecord.schedule.workStartTime);
        }
        expectTrue("save after record slot recovery",
                   AttendanceSettings::saveRecord(settings, recordDate, secondRecord));
        QSettings reopened;
        expectTrue("reuse corrupt record slot", activeSlotGroup(reopened, recordGroup) == corruptRecordSlot);
        const auto saved = AttendanceSettings::loadRecord(reopened, recordDate, unrelatedFallback);
        expectTrue("reopen updated record", saved && saved->arrivalTime == secondRecord.arrivalTime);
        expectTrue("reopen updated settings",
                   AttendanceSettings::loadGlobalSettings(reopened).schedule.workStartTime ==
                       secondGlobalSettings.schedule.workStartTime);

        AttendanceRecord invalidMealSubsidyRecord;
        invalidMealSubsidyRecord.schedule.mealSubsidyTime = QTime();
        expectFalse("invalid meal subsidy time cannot save",
                    AttendanceSettings::saveRecord(settings, QDate(2026, 8, 18), invalidMealSubsidyRecord));

        const QDate corruptLegacyDate(2026, 8, 19);
        const QString corruptLegacyGroup = corruptLegacyDate.toString(Qt::ISODate);
        settings.setValue(corruptLegacyGroup + u"/arrival"_s, u"09:00"_s);
        settings.setValue(corruptLegacyGroup + u"/departure"_s, u"18:00"_s);
        settings.setValue(corruptLegacyGroup + u"/needAverageCal"_s, true);
        settings.setValue(corruptLegacyGroup + u"/complete"_s, true);
        writeLegacySchedule(settings, corruptLegacyGroup, WorkSchedule { });
        settings.setValue(corruptLegacyGroup + u"/workStart"_s, u"invalid"_s);

        expectFalse("corrupt committed legacy record does not load",
                    AttendanceSettings::loadRecord(settings, corruptLegacyDate, WorkSchedule { }).has_value());
        expectTrue("corrupt committed date does not block migration",
                   AttendanceSettings::migrateLegacyRecords(settings, WorkSchedule { }));
        expectEqual("migration publishes version", settings.value(u"metadata/storageVersion"_s).toInt(), 5);
        expectTrue("corrupt committed date remains visible",
                   AttendanceSettings::loadMonth(QSettings { }, corruptLegacyDate, { })
                       .corruptDates.contains(corruptLegacyDate));
        expectFalse("corrupt committed legacy record has no active slot",
                    settings.contains(corruptLegacyGroup + u"/activeSlot"_s));
        expectTrue("corrupt committed legacy value is preserved",
                   settings.value(corruptLegacyGroup + u"/workStart"_s).toString() == u"invalid"_s);

        settings.clear();
    }

    void testPunchWithDamagedLegacyData()
    {
        QSettings settings;
        settings.clear();
        const QDate damaged(2000, 1, 1);
        const QDate valid = damaged.addDays(1);
        settings.setValue(u"2000-01-01/complete"_s, false);
        settings.setValue(u"2000-01-01/needAverageCal"_s, u"bad"_s);
        settings.setValue(u"2000-01-02/arrival"_s, u"08:00"_s);
        settings.setValue(u"2000-01-02/departure"_s, u"17:00"_s);
        const QDateTime start(QDate(2026, 6, 1), QTime(9, 0));
        expectTrue("unrelated punch migrates healthy dates", AttendanceSettings::punchIn(settings, start, { }));
        QSettings reopened;
        expectEqual("version protects new punch", reopened.value(u"metadata/storageVersion"_s).toInt(), 5);
        const auto pending = AttendanceSettings::loadRecord(reopened, start.date(), { });
        expectTrue("pending punch reopens", pending && pending->state == RecordState::Pending);
        const auto month = AttendanceSettings::loadMonth(reopened, damaged, { });
        expectTrue("interrupted legacy date listed as corrupt", month.corruptDates.contains(damaged));
        expectTrue("healthy date migrated",
                   month.records.value(valid).arrivalTime == QTime(8, 0) &&
                       reopened.contains(u"2000-01-02/activeSlot"_s));
        expectFalse("damaged legacy date cannot be overwritten",
                    AttendanceSettings::saveRecord(reopened, damaged, { }));
        expectTrue("invalid field preserved", reopened.value(u"2000-01-01/needAverageCal"_s).toString() == u"bad");
        settings.clear();
    }

    void testMissingSlotSelector()
    {
        using namespace AttendanceSettings;
        QSettings store;
        store.clear();
        const QDate date(2026, 6, 1);
        const auto group = date.toString(Qt::ISODate);
        const auto selector = group + u"/activeSlot";
        AttendanceRecord first;
        first.departureTime = QTime(19, 0);
        expectTrue("seed one readable slot", saveRecord(store, date, first));
        store.remove(selector);
        store.sync();
        QSettings reopened;
        const auto backup = AttendanceBackup::capture(reopened);
        expectTrue("unique slot included in backup", backup && backup->records.value(date) == first);
        expectTrue("same slots can be saved", saveRecord(store, date, first));
        store.remove(selector);
        expectTrue("identical slots agree", loadRecord(reopened, date, { }) == first);
        expectTrue("seed divergent slots", saveRecord(store, date, { }));
        store.remove(selector);
        store.setValue(group + u"/arrival", u"07:30"_s);
        store.setValue(group + u"/departure", u"16:30"_s);
        store.sync();
        expectTrue("ambiguous slots cannot revive legacy data",
                   loadMonth(reopened, date, { }).corruptDates.contains(date));
        expectFalse("no incomplete backup", AttendanceBackup::capture(reopened).has_value());
        expectFalse("no accidental punch", punchIn(reopened, { date, QTime(9, 0) }, { }));
        expectFalse("no overwrite", saveRecord(reopened, date, first));
        expectTrue("migration leaves both slots intact",
                   migrateLegacyRecords(store, { }) && !store.contains(selector) &&
                       store.value(group + u"/slots/0/departure").toString() == u"19:00" &&
                       store.value(group + u"/slots/1/departure").toString() == u"18:00");
        store.setValue(selector, 9);
        expectTrue("invalid selector cannot guess latest",
                   loadRecord(store, date, { }) == std::unexpected(RecordReadError::Corrupt));
        store.clear();
        store.setValue(group + u"/slots/0/complete", false);
        expectTrue("unfinished slot is not a valid record or blank day",
                   loadRecord(store, date, { }) == std::unexpected(RecordReadError::Corrupt));
        store.clear();
        store.setValue(group + u"/slots/0/details", u"orphan"_s);
        expectTrue("orphaned slot prevents overwriting",
                   !punchIn(store, { date, QTime(9, 0) }, { }) && !AttendanceBackup::capture(store) &&
                       store.value(group + u"/slots/0/details").toString() == u"orphan");
        store.clear();
        GlobalSettings rules;
        rules.targetOvertimeMinutes = 75;
        rules.schedule.workStartTime = QTime(8, 0);
        rules.plan.ledger.append({ date, 90, u"期初"_s });
        rules.plan.templates.insert(u"早班"_s, WorkSchedule { });
        expectTrue("seed global slots", saveGlobalSettings(store, rules) && saveGlobalSettings(store, { }));
        store.remove(u"settings/activeSlot"_s);
        store.remove(u"metadata/storageVersion"_s);
        store.setValue(group + u"/arrival", u"08:00"_s);
        store.setValue(group + u"/departure", u"18:00"_s);
        store.sync();
        expectTrue("conflicting settings require explicit repair",
                   loadGlobalSettings(reopened).requiresRepair && !canAutoRepairGlobalSettings(reopened));
        expectTrue("ambiguous settings defer legacy snapshots",
                   !migrateLegacyRecords(store, { }) && !store.contains(selector));
        QTemporaryDir directory;
        const auto file = directory.filePath(u"original.ini"_s);
        expectTrue("unresolved settings never auto-save",
                   !saveGlobalSettings(store, { }) && recoveryChoices(store).value(0) == rules &&
                       !store.contains(u"settings/activeSlot"_s));
        expectTrue("explicit choice preserves plan and raw copy",
                   directory.isValid() && recoverSettings(store, 0, file) && loadGlobalSettings(reopened) == rules &&
                       QSettings(file, QSettings::IniFormat).contains(u"settings/slots/0/plan"_s));
        expectTrue("migration allowed after repair", migrateLegacyRecords(store, loadGlobalSettings(store).schedule));
        const auto migrated = loadRecord(reopened, date, { });
        expectTrue("legacy migration after explicit choice uses recovered schedule",
                   store.contains(selector) && migrated && migrated->schedule == rules.schedule);
        store.clear();
        store.setValue(u"settings/slots/0/plan"_s, u"broken"_s);
        const auto resetFile = directory.filePath(u"reset.ini"_s);
        expectTrue("only unreadable settings allow reset after safety copy",
                   !recoverSettings(store, -1, file) && recoverSettings(store, -1, resetFile) &&
                       loadGlobalSettings(reopened) == GlobalSettings { } &&
                       QSettings(resetFile, QSettings::IniFormat).value(u"settings/slots/0/plan"_s).toString() ==
                           u"broken");
        store.clear();
    }

    void testMissingOvertimeFlag()
    {
        QSettings settings;
        settings.clear();
        const QDate date(2026, 6, 1);
        AttendanceRecord holiday;
        AttendanceRecords::setDayType(holiday, date, DayType::Holiday);
        expectTrue("save holiday backup", AttendanceSettings::saveRecord(settings, date, holiday));
        const auto backup = activeSlotGroup(settings, date.toString(Qt::ISODate));
        holiday.departureTime = QTime(19, 0);
        expectTrue("save updated holiday", AttendanceSettings::saveRecord(settings, date, holiday));
        settings.remove(activeSlotGroup(settings, date.toString(Qt::ISODate)) + u"/allWorkIsOvertime");
        settings.sync();
        const auto restored = AttendanceSettings::loadRecord(QSettings { }, date, { });
        expectTrue("missing v3 flag restores holiday backup",
                   restored && restored->allWorkIsOvertime && restored->departureTime == QTime(18, 0));
        settings.remove(backup + u"/allWorkIsOvertime");
        settings.sync();
        const auto unreadable = AttendanceSettings::loadRecord(QSettings { }, date, { });
        expectTrue("missing v3 flags cannot silently change overtime",
                   !unreadable && unreadable.error() == AttendanceSettings::RecordReadError::Corrupt);
        settings.clear();
    }

    void testIncompleteAndInvalidRecords()
    {
        QSettings settings;
        settings.clear();

        const QDate date(2026, 8, 12);
        const QString group = date.toString(Qt::ISODate);
        settings.setValue(group + u"/arrival"_s, u"09:00"_s);
        const auto partial = AttendanceSettings::loadRecord(settings, date, { });
        expectTrue("partial legacy record is not an empty date",
                   !partial && partial.error() == AttendanceSettings::RecordReadError::Corrupt);

        settings.setValue(group + u"/departure"_s, u"18:00"_s);
        expectTrue("complete legacy record loads",
                   AttendanceSettings::loadRecord(settings, date, WorkSchedule { }).has_value());

        settings.setValue(group + u"/complete"_s, false);
        expectTrue("incomplete marker is corrupt",
                   AttendanceSettings::loadRecord(settings, date, { }) ==
                       std::unexpected(AttendanceSettings::RecordReadError::Corrupt));

        AttendanceRecord invalidRecord;
        invalidRecord.departureTime = invalidRecord.arrivalTime;
        expectFalse("invalid record cannot save",
                    AttendanceSettings::saveRecord(settings, date.addDays(1), invalidRecord));

        AttendanceSettings::GlobalSettings incompleteGlobalSettings;
        incompleteGlobalSettings.schedule.workEndTime = incompleteGlobalSettings.schedule.workStartTime;
        expectFalse("invalid global settings cannot save",
                    AttendanceSettings::saveGlobalSettings(settings, incompleteGlobalSettings));

        settings.setValue(u"settings/complete"_s, false);
        const AttendanceSettings::GlobalSettings loadedIncompleteGlobalSettings =
            AttendanceSettings::loadGlobalSettings(settings);
        expectTrue("incomplete global settings require repair", loadedIncompleteGlobalSettings.requiresRepair);

        settings.clear();
    }

    void testResumedShiftRecovery()
    {
        using namespace AttendanceSettings;
        QSettings store;
        store.clear();
        const QDate date(2026, 6, 1);
        store.setValue(u"metadata/storageVersion"_s, 3);
        expectTrue("upgrade v3", migrateLegacyRecords(store, { }));
        expectTrue("start", punchIn(store, { date, QTime(9, 0) }, { }));
        expectTrue("first end", punchOut(store, date, { date, QTime(12, 0) }));
        expectFalse("resume must be later", resume(store, { date, QTime(12, 0) }));
        expectTrue("resume", resume(store, { date, QTime(14, 0) }));
        const auto pending = loadRecord(QSettings { }, date, { });
        expectTrue("two spans pending", pending && pending->details.gaps == QList<MinuteRange> { { 720, 840 } });
        expectFalse("no empty segment", punchOut(store, date, { date, QTime(14, 0) }));
        expectTrue("last end", punchOut(store, date, { date, QTime(18, 0) }));
        auto invalid = AttendanceRecord { };
        invalid.details.gaps = { { 720, 840 }, { 800, 900 } };
        expectFalse("overlapping gaps", saveRecord(store, date, invalid));
        store.remove(activeSlotGroup(store, date.toString(Qt::ISODate)) + u"/details");
        store.sync();
        expectTrue("interrupted detail falls back to prior shift", loadRecord(QSettings { }, date, { }) == pending);
    }

    void testPersonalRules()
    {
        using namespace AttendanceSettings;
        QSettings store;
        store.clear();
        const QDate first(2024, 6, 1);
        GlobalSettings settings;
        WorkSchedule early;
        early.workStartTime = QTime(8, 0);
        auto& plan = settings.plan;
        plan.cycle = { .first = first, .last = first.addDays(29), .days = { early, std::nullopt } };
        plan.pay = { .enabled = true, .hourlyCents = 5000 };
        plan.ledger.append({ first, 90, u"期初"_s });
        expectTrue("seed policy slots", saveGlobalSettings(store, settings) && saveGlobalSettings(store, settings));
        auto broken = plan.toJson();
        broken.remove(u"pay"_s);
        store.setValue(activeSlotGroup(store, u"settings"_s) + u"/plan", QJsonDocument(broken).toJson());
        store.sync();
        const auto fallback = loadGlobalSettings(QSettings { });
        expectTrue("corrupt profile falls back without losing ledger",
                   fallback.requiresRepair && fallback.plan == plan);
        expectTrue("cycle punch", punchIn(store, { first, QTime(8, 0) }, { }, { }, plan.cycle));
        const auto pending = loadRecord(QSettings { }, first, { });
        expectTrue("saved snapshot wins",
                   pending && pending->schedule == early && pending->dayType == DayType::Workday &&
                       AttendanceRecords::planned(first, { }, { }, &*pending) == *pending);

        RecordRange data;
        auto& holiday = data.records[first];
        AttendanceRecords::setDayType(holiday, first, DayType::Holiday);
        holiday.departureTime = QTime(10, 0);
        auto& rest = data.records[first.addDays(1)];
        AttendanceRecords::setDayType(rest, first.addDays(1), DayType::Rest);
        rest.departureTime = QTime(10, 0);
        data.records[first.addDays(2)].departureTime = QTime(19, 30);
        data.records[first.addDays(3)].arrivalTime = QTime(10, 0);
        const auto report = AttendanceStatistics::buildMonthlyReport(first, data, { .offsetEnabled = true });
        const auto estimate = plan.pay.estimate(report);
        expectTrue("raw pay bands unaffected by monthly offset",
                   report.totals.offsetMinutes == 60 &&
                       estimate.cents == std::array<qint64, 3> { 7500, 10000, 15000 } && estimate.total() == 32500);
    }

    void testRecordRanges()
    {
        using namespace AttendanceSettings;
        QSettings store;
        store.clear();
        const QDate first(2024, 2, 1), last(2024, 2, 29), corrupt(2024, 2, 12);
        for (const auto date : { first.addDays(-1), first, last, last.addDays(1) }) {
            expectTrue("seed range", saveRecord(store, date, { }));
        }
        store.setValue(corrupt.toString(Qt::ISODate) + u"/activeSlot", 0);
        store.setValue(u"2024-02-13-extra/arrival"_s, u"08:00"_s);
        store.sync();
        const auto all = loadAll(QSettings { }, { });
        expectTrue("only canonical groups across months",
                   all.records.size() == 4 && all.corruptDates == QSet<QDate> { corrupt });
        const auto month = loadMonth(store, last, { }, last);
        expectTrue("exclude current draft without losing corruption",
                   month.records.keys() == QList<QDate> { first } && month.corruptDates == all.corruptDates);
        expectTrue("exclude corrupt date from both outputs",
                   loadMonth(store, first, { }, corrupt).corruptDates.isEmpty());
    }

    void testUnsupportedDatesPreserveStorage()
    {
        QSettings settings;
        settings.clear();
        const QDate validDate(2026, 6, 1);
        expectTrue("save sentinel record", AttendanceSettings::saveRecord(settings, validDate, { }));
        settings.setValue(u"sentinel"_s, 42);
        const auto keys = settings.allKeys();
        for (const QDate date : { QDate(), QDate(-1, 1, 1), QDate(10000, 1, 1) }) {
            const auto result = AttendanceSettings::loadRecord(settings, date, { });
            expectTrue("unsupported date read",
                       !result && result.error() == AttendanceSettings::RecordReadError::UnsupportedDate);
            expectFalse("unsupported date save", AttendanceSettings::saveRecord(settings, date, { }));
            expectFalse("unsupported date delete", AttendanceSettings::removeRecord(settings, date));
        }
        expectTrue("unsupported dates preserve keys", settings.allKeys() == keys);
        expectEqual("root sentinel survives", settings.value(u"sentinel"_s).toInt(), 42);
        expectTrue("sentinel record survives", AttendanceSettings::loadRecord(settings, validDate, { }).has_value());
        settings.clear();
    }

    void testStrictBooleanRecovery()
    {
        QSettings settings;
        settings.clear();
        const QDate date(2026, 6, 1);
        AttendanceRecord first;
        first.needAverageCal = false;
        expectTrue("save excluded snapshot", AttendanceSettings::saveRecord(settings, date, first));
        expectTrue("save included snapshot", AttendanceSettings::saveRecord(settings, date, { }));
        const QString active = activeSlotGroup(settings, date.toString(Qt::ISODate));
        for (const QString& field : { u"/complete"_s, u"/needAverageCal"_s }) {
            settings.setValue(active + field, u"invalid"_s);
            const auto recovered = AttendanceSettings::loadRecord(settings, date, { });
            expectTrue("invalid boolean recovers excluded snapshot", recovered && !recovered->needAverageCal);
            settings.setValue(active + field, true);
        }

        AttendanceSettings::GlobalSettings globals;
        expectTrue("save first rules", AttendanceSettings::saveGlobalSettings(settings, globals));
        globals.targetOvertimeMinutes = 60;
        expectTrue("save changed rules", AttendanceSettings::saveGlobalSettings(settings, globals));
        const QString activeGlobal = activeSlotGroup(settings, u"settings"_s);
        for (const QString& field : { u"/complete"_s, u"/mealSubsidyEnabled"_s, u"/overtimeOffsetsMissingWork"_s }) {
            const QVariant original = settings.value(activeGlobal + field);
            settings.setValue(activeGlobal + field, u"invalid"_s);
            const auto recovered = AttendanceSettings::loadGlobalSettings(settings);
            expectTrue("invalid rule recovers previous slot",
                       recovered.requiresRepair && recovered.targetOvertimeMinutes == 150);
            settings.setValue(activeGlobal + field, original);
        }
        settings.clear();
    }

    void testOverlappingPunches()
    {
        using namespace AttendanceSettings;
        QSettings store;
        store.clear();
        const QDate first(2026, 6, 30), second(2026, 7, 1);
        const QDateTime start(second, QTime(9, 0)), finish(second, QTime(10, 0));
        expectTrue("pending yesterday allows today",
                   punchIn(store, { first, QTime(22, 0) }, { }) && punchIn(store, start, { }));
        expectFalse("no silent overlap on yesterday's punch", punchOut(store, first, finish));
        const auto previous = loadRecord(QSettings { }, first, { });
        expectTrue("cancel preserves pending", previous && previous->state == RecordState::Pending);
        expectTrue("confirm overlap with pending today", punchOut(store, first, finish, [&](const auto& overlaps) {
                       return overlaps.size() == 1 && overlaps.first().date == second && overlaps.first().pending;
                   }));
        const QDateTime end(second, QTime(18, 0));
        expectFalse("protect today's punch too", punchOut(store, second, end));
        expectTrue("confirm completed overlap", punchOut(store, second, end, [](const auto& overlaps) {
                       return overlaps.size() == 1 && !overlaps.first().pending &&
                              overlaps.first().start == QTime(9, 0) && overlaps.first().end == QTime(10, 0);
                   }));
        expectTrue("batch preview compares proposed shifts rather than old neighbors",
                   overlapsForChanges(store, { { first, { } }, { second, { } } }).isEmpty());
        expectTrue("remove second shift", removeRecord(store, second));
        expectFalse("start before yesterday's recorded departure requires confirmation", punchIn(store, start, { }));
        expectTrue("adjacent shifts allowed", punchIn(store, finish, { }));
        store.clear();
    }

    void testLegacyWeekendFlags()
    {
        using namespace AttendanceSettings;
        QSettings settings;
        const QDate saturday(2026, 6, 6);
        const auto group = saturday.toString(Qt::ISODate);
        const WorkSchedule custom { .workStartTime = QTime(8, 30), .workEndTime = QTime(17, 30) };
        for (const int version : { 1, 2 }) {
            settings.clear();
            AttendanceRecord weekend { .allWorkIsOvertime = version == 2 };
            expectTrue("seed weekend slot", saveRecord(settings, saturday, weekend));
            const auto slot = activeSlotGroup(settings, group);
            for (const auto& field : { u"/state"_s, u"/nextDay"_s, u"/dayType"_s }) {
                settings.remove(slot + field);
            }
            if (version == 1) {
                settings.remove(slot + u"/allWorkIsOvertime");
            }
            settings.setValue(u"metadata/storageVersion"_s, version);
            expectTrue("migrate legacy weekend", migrateLegacyRecords(settings, custom));
            expectTrue("preserve saved schedule and version-specific overtime default",
                       loadRecord(QSettings { }, saturday, custom) == weekend);
        }

        const AttendanceRecord previous { .allWorkIsOvertime = true };
        expectFalse("reject weekday override", saveRecord(settings, saturday.addDays(2), previous));
        expectTrue("change weekend option", saveRecord(settings, saturday, { }));
        settings.setValue(activeSlotGroup(settings, group) + u"/allWorkIsOvertime"_s, u"invalid"_s);
        settings.sync();
        expectTrue("invalid weekend flag recovers previous slot", loadRecord(QSettings { }, saturday, { }) == previous);
    }

    void testOvernightPunchAndMarkers()
    {
        QSettings settings;
        settings.clear();
        const QDate date(2026, 8, 31);
        const WorkSchedule custom { .workStartTime = QTime(8, 30), .workEndTime = QTime(17, 30) };
        const auto fresh = AttendanceRecords::createRecord(date, custom);
        expectTrue("prefill both times from schedule",
                   fresh.arrivalTime == QTime(8, 30) && fresh.departureTime == QTime(17, 30));
        const QDateTime start(date, QTime(8, 32, 59));
        expectTrue("start shift", AttendanceSettings::punchIn(settings, start, custom));
        expectFalse("duplicate start refused", AttendanceSettings::punchIn(settings, start, { }));
        expectFalse("zero minute refused", AttendanceSettings::punchOut(settings, date, start));
        expectFalse("long shift refused", AttendanceSettings::punchOut(settings, date, start.addDays(1).addSecs(60)));
        const auto pending = AttendanceSettings::loadRecord(QSettings { }, date, { });
        expectTrue("draft reopens without departure",
                   pending && pending->state == RecordState::Pending && pending->arrivalTime == QTime(8, 32) &&
                       !pending->departureTime.isValid());
        const QDateTime end(date.addDays(1), QTime(0, 30));
        expectTrue("end across month", AttendanceSettings::punchOut(settings, date, end));
        expectFalse("cannot replace completed shift", AttendanceSettings::punchOut(settings, date, end));
        const auto closed = AttendanceSettings::loadRecord(QSettings { }, date, { });
        expectTrue("overnight reopens",
                   closed && closed->state == RecordState::Complete && closed->nextDay &&
                       closed->departureTime == QTime(0, 30) && closed->schedule.workEndTime == custom.workEndTime);
        const auto slot = activeSlotGroup(settings, date.toString(Qt::ISODate));
        settings.remove(slot + u"/nextDay");
        settings.sync();
        const auto recovered = AttendanceSettings::loadRecord(QSettings { }, date, { });
        expectTrue("incomplete v3 falls back to draft", recovered && recovered->state == RecordState::Pending);

        auto marker = fresh;
        marker.state = RecordState::Marker;
        marker.arrivalTime = { };
        marker.departureTime = { };
        const auto holiday = date.addDays(1);
        AttendanceRecords::setDayType(marker, holiday, DayType::Leave);
        expectTrue("save leave", AttendanceSettings::saveRecord(settings, holiday, marker));
        expectFalse("punch cannot replace leave", AttendanceSettings::punchIn(settings, end, custom));
        AttendanceRecords::setDayType(marker, holiday, DayType::Holiday);
        expectTrue("save holiday", AttendanceSettings::saveRecord(settings, holiday, marker));
        expectTrue("start on holiday", AttendanceSettings::punchIn(settings, end, custom));
        const auto marked = AttendanceSettings::loadRecord(QSettings { }, holiday, { });
        expectTrue("holiday override retained",
                   marked && marked->allWorkIsOvertime && !marked->needAverageCal &&
                       marked->dayType == DayType::Holiday);
    }

    void testNewerStorageProtection()
    {
        QSettings settings;
        settings.clear();
        const QDate futureDate(2026, 6, 1);
        constexpr int futureVersion = AttendanceSettings::CurrentStorageVersion + 1;
        settings.setValue(u"metadata/storageVersion"_s, futureVersion);
        settings.setValue(u"2026-06-01/futureField"_s, 42);
        const auto keys = settings.allKeys();
        expectTrue("detect newer version", AttendanceSettings::hasNewerStorageVersion(settings));
        expectFalse("future settings protected", AttendanceSettings::saveGlobalSettings(settings, { }));
        expectFalse("future reminders protected", AttendanceSettings::saveReminders(settings, true));
        expectFalse("future record protected", AttendanceSettings::saveRecord(settings, futureDate, { }));
        expectFalse("future delete protected", AttendanceSettings::removeRecord(settings, futureDate));
        expectFalse("future migration protected", AttendanceSettings::migrateLegacyRecords(settings, { }));
        expectTrue("future keys preserved",
                   keys == settings.allKeys() && settings.value(u"2026-06-01/futureField"_s).toInt() == 42 &&
                       settings.value(u"metadata/storageVersion"_s).toInt() == futureVersion);
    }
} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!isolateSettings(directory, u"AttendanceSettingsTests"_s)) {
        return 1;
    }
    testSettingsStorage();
    testVersionedRecoveryAndStrictSnapshots();
    testPunchWithDamagedLegacyData();
    testMissingSlotSelector();
    testMissingOvertimeFlag();
    testIncompleteAndInvalidRecords();
    testUnsupportedDatesPreserveStorage();
    testStrictBooleanRecovery();
    testLegacyWeekendFlags();
    testOvernightPunchAndMarkers();
    testOverlappingPunches();
    testResumedShiftRecovery();
    testPersonalRules();
    testRecordRanges();
    testNewerStorageProtection();
    return failures == 0 ? 0 : 1;
}
