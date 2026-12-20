#include "Application/AttendanceMainWindow.h"
#include "Settings/AttendanceBackup.h"
#include "Settings/AttendanceSettings.h"

#include <QApplication>
#include "Settings/GlobalSettingsDialog.h"
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QEventLoop>
#include <QLabel>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <iostream>

using namespace Qt::StringLiterals;

namespace {
    int failures = 0;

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

    void expectTrue(const char* name, bool value)
    {
        if (value) {
            return;
        }

        std::cerr << name << ": expected true\n";
        failures++;
    }

    void expectFalse(const char* name, bool value)
    {
        if (!value) {
            return;
        }

        std::cerr << name << ": expected false\n";
        failures++;
    }

    void expectEqual(const char* name, int actual, int expected)
    {
        if (actual == expected) {
            return;
        }

        std::cerr << name << ": expected " << expected << ", got " << actual << '\n';
        failures++;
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
        expectFalse("record removed", AttendanceSettings::hasRecord(settings, weekday));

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
        expectEqual("record storage version", settings.value(u"metadata/storageVersion"_s).toInt(), 4);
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
        expectEqual("migration publishes version", settings.value(u"metadata/storageVersion"_s).toInt(), 4);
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
        expectEqual("version protects new punch", reopened.value(u"metadata/storageVersion"_s).toInt(), 4);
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
        {
            AttendanceMainWindow window;
            expectTrue("startup does not overwrite conflicting settings",
                       loadGlobalSettings(reopened).requiresRepair && !reopened.contains(u"settings/activeSlot"_s) &&
                           reopened.value(u"settings/slots/0/targetOvertimeMinutes"_s).toInt() == 75);
        }
        expectTrue("ambiguous settings defer legacy snapshots",
                   !migrateLegacyRecords(store, { }) && !store.contains(selector));
        GlobalSettingsDialog dialog;
        dialog.findChild<QDoubleSpinBox*>()->setValue(1.5);
        dialog.accept();
        QTemporaryDir directory;
        const auto file = directory.filePath(u"original.ini"_s);
        expectTrue("unresolved settings never auto-save",
                   !saveGlobalSettings(store, { }) && recoveryChoices(store).value(0) == rules &&
                       !store.contains(u"settings/activeSlot"_s));
        expectTrue("explicit choice preserves plan and raw copy",
                   directory.isValid() && recoverSettings(store, 0, file) && loadGlobalSettings(reopened) == rules &&
                       QSettings(file, QSettings::IniFormat).contains(u"settings/slots/0/plan"_s));
        dialog.reload();
        const auto migrated = loadRecord(reopened, date, { });
        expectTrue("legacy migration after explicit choice uses recovered schedule",
                   store.contains(selector) && migrated && migrated->schedule == rules.schedule);
        store.remove(u"settings/activeSlot"_s);
        store.remove(u"settings/slots/1"_s);
        {
            AttendanceMainWindow window;
            expectTrue("unambiguous settings repaired", loadGlobalSettings(reopened) == rules);
        }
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
        expectFalse("partial record has no record", AttendanceSettings::hasRecord(settings, date));
        const auto partial = AttendanceSettings::loadRecord(settings, date, { });
        expectTrue("partial legacy record is not an empty date",
                   !partial && partial.error() == AttendanceSettings::RecordReadError::Corrupt);

        settings.setValue(group + u"/departure"_s, u"18:00"_s);
        expectTrue("complete legacy record loads",
                   AttendanceSettings::loadRecord(settings, date, WorkSchedule { }).has_value());

        settings.setValue(group + u"/complete"_s, false);
        expectFalse("incomplete marker hides record", AttendanceSettings::hasRecord(settings, date));

        AttendanceRecord invalidRecord;
        invalidRecord.departureTime = invalidRecord.arrivalTime;
        expectFalse("invalid record cannot save", AttendanceSettings::saveRecord(settings, date, invalidRecord));

        AttendanceSettings::GlobalSettings incompleteGlobalSettings;
        incompleteGlobalSettings.schedule.workEndTime = incompleteGlobalSettings.schedule.workStartTime;
        expectFalse("invalid global settings cannot save",
                    AttendanceSettings::saveGlobalSettings(settings, incompleteGlobalSettings));

        settings.setValue(u"settings/complete"_s, false);
        const AttendanceSettings::GlobalSettings loadedIncompleteGlobalSettings =
            AttendanceSettings::loadGlobalSettings(settings);
        expectTrue("incomplete global settings require repair", loadedIncompleteGlobalSettings.requiresRepair);

        expectFalse("invalid date has no record", AttendanceSettings::hasRecord(settings, QDate()));
        expectFalse("invalid date cannot save",
                    AttendanceSettings::saveRecord(settings, QDate(), AttendanceRecord { }));
        expectFalse("invalid date cannot remove", AttendanceSettings::removeRecord(settings, QDate()));

        settings.clear();
    }

    void testMonthlyOffsetAcrossDates()
    {
        QSettings settings;
        settings.clear();

        AttendanceSettings::GlobalSettings globalSettings;
        globalSettings.overtimeOffsetsMissingWork = true;
        globalSettings.targetOvertimeMinutes = 0;
        expectTrue("monthly global settings save", AttendanceSettings::saveGlobalSettings(settings, globalSettings));

        const QDate firstDate(QDate::currentDate().year(), QDate::currentDate().month(), 1);
        AttendanceRecord missingWorkRecord = AttendanceRecords::createRecord(firstDate, globalSettings.schedule);
        missingWorkRecord.arrivalTime = QTime(10, 0);
        missingWorkRecord.departureTime = QTime(18, 0);
        expectTrue("monthly missing record save",
                   AttendanceSettings::saveRecord(settings, firstDate, missingWorkRecord));

        const QDate secondDate = firstDate.addDays(1);
        AttendanceRecord overtimeRecord = AttendanceRecords::createRecord(secondDate, globalSettings.schedule);
        overtimeRecord.arrivalTime = QTime(9, 0);
        overtimeRecord.departureTime = QTime(23, 0);
        expectTrue("monthly overtime record save",
                   AttendanceSettings::saveRecord(settings, secondDate, overtimeRecord));

        {
            AttendanceMainWindow window;
            auto* overtimeLabel = window.findChild<QLabel*>(u"statsOvertimeValueLabel"_s);
            auto* missingWorkLabel = window.findChild<QLabel*>(u"statsMissingWorkValueLabel"_s);
            auto* checkBox = window.findChild<QCheckBox*>(u"overtimeOffsetsMissingWorkCheckBox"_s);
            expectTrue("monthly overtime value exists", overtimeLabel != nullptr);
            expectTrue("monthly missing work value exists", missingWorkLabel != nullptr);
            expectTrue("monthly offset checkbox exists", checkBox != nullptr);
            if (overtimeLabel && missingWorkLabel && checkBox) {
                expectTrue("cross-date offset remaining overtime", overtimeLabel->text() == u"3小时30分钟"_s);
                expectTrue("cross-date offset clears missing work", missingWorkLabel->text() == u"0分钟"_s);
                expectTrue("cleared deficit uses normal text",
                           missingWorkLabel->property("tone").toString() == u"neutral"_s);

                checkBox->setChecked(false);
                QApplication::processEvents();
                expectTrue("disabled cross-date offset keeps overtime", overtimeLabel->text() == u"4小时30分钟"_s);
                expectTrue("disabled cross-date offset keeps missing work", missingWorkLabel->text() == u"1小时"_s);
                expectTrue("positive deficit uses error color",
                           missingWorkLabel->property("tone").toString() == u"error"_s);
            }
        }

        settings.clear();
    }

    void testMonthlyOvertimeWithoutTargetWorkDays()
    {
        QSettings settings;
        settings.clear();

        AttendanceSettings::GlobalSettings globalSettings;
        expectTrue("zero target workdays global settings save",
                   AttendanceSettings::saveGlobalSettings(settings, globalSettings));

        const QDate date(QDate::currentDate().year(), QDate::currentDate().month(), 1);
        AttendanceRecord record = AttendanceRecords::createRecord(date, globalSettings.schedule);
        record.needAverageCal = false;
        record.departureTime = QTime(23, 0);
        expectTrue("excluded overtime record save", AttendanceSettings::saveRecord(settings, date, record));

        AttendanceMainWindow window;
        auto* const overtimeLabel = window.findChild<QLabel*>(u"statsOvertimeLabel"_s);
        auto* const overtimeValue = window.findChild<QLabel*>(u"statsOvertimeValueLabel"_s);
        auto* const targetValue = window.findChild<QLabel*>(u"statsTargetValueLabel"_s);
        expectTrue("zero target workdays overtime label exists", overtimeLabel != nullptr);
        expectTrue("zero target workdays overtime value exists", overtimeValue != nullptr);
        expectTrue("zero target workdays target value exists", targetValue != nullptr);
        if (overtimeLabel && overtimeValue && targetValue) {
            expectTrue("zero target workdays shows total label", overtimeLabel->text() == u"总加班"_s);
            expectTrue("zero target workdays preserves total overtime", overtimeValue->text() == u"4小时30分钟"_s);
            expectTrue("zero target workdays has no target difference", targetValue->text() == u"--"_s);
        }

        settings.clear();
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
        expectTrue("sentinel record survives", AttendanceSettings::hasRecord(settings, validDate));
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
} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QTemporaryDir settingsDirectory;
    if (!settingsDirectory.isValid()) {
        std::cerr << "failed to create temporary settings directory\n";
        return 1;
    }

    QCoreApplication::setOrganizationName(u"AttendanceAppTests"_s);
    QCoreApplication::setApplicationName(u"AttendanceSettingsTests"_s);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());

    testSettingsStorage();
    testVersionedRecoveryAndStrictSnapshots();
    testPunchWithDamagedLegacyData();
    testMissingSlotSelector();
    testMissingOvertimeFlag();
    testIncompleteAndInvalidRecords();
    testUnsupportedDatesPreserveStorage();
    testStrictBooleanRecovery();
    testOverlappingPunches();

    {
        AttendanceMainWindow window;
        auto* checkBox = window.findChild<QCheckBox*>(u"overtimeOffsetsMissingWorkCheckBox"_s);
        auto* saveTimer = window.findChild<QTimer*>(u"globalSettingsSaveTimer"_s);
        expectTrue("offset checkbox exists", checkBox != nullptr);
        expectTrue("global settings save timer exists", saveTimer != nullptr);
        if (checkBox) {
            expectFalse("offset default", checkBox->isChecked());
            checkBox->setChecked(true);
            expectTrue("global settings save is deferred", saveTimer && saveTimer->isActive());

            auto* status = window.findChild<QLabel*>(u"settingsStatusLabel"_s);
            expectTrue("pending global rule status", status && status->text() == u"等待保存"_s);
            QSettings immediateSettings;
            expectFalse("deferred setting is not persisted immediately",
                        AttendanceSettings::loadGlobalSettings(immediateSettings).overtimeOffsetsMissingWork);

            QEventLoop saveWait;
            QTimer::singleShot(400, &saveWait, &QEventLoop::quit);
            saveWait.exec();
            expectTrue("saved global rule status", status && status->text() == u"已保存"_s);
            QSettings savedSettings;
            expectTrue("debounced setting is persisted after timeout",
                       AttendanceSettings::loadGlobalSettings(savedSettings).overtimeOffsetsMissingWork);

            checkBox->setChecked(false);
            expectTrue("second global settings save is deferred", saveTimer && saveTimer->isActive());
        }
    }

    QSettings settings;
    settings.sync();
    expectFalse("pending setting is persisted on window destruction",
                AttendanceSettings::loadGlobalSettings(settings).overtimeOffsetsMissingWork);

    {
        AttendanceMainWindow window;
        auto* checkBox = window.findChild<QCheckBox*>(u"overtimeOffsetsMissingWorkCheckBox"_s);
        expectTrue("persisted offset checkbox exists", checkBox != nullptr);
        if (checkBox) {
            expectFalse("persisted offset value", checkBox->isChecked());
        }
    }

    testMonthlyOffsetAcrossDates();
    testMonthlyOvertimeWithoutTargetWorkDays();

    settings.clear();
    AttendanceSettings::GlobalSettings precise;
    precise.targetOvertimeMinutes = 95;
    expectTrue("save precise target", AttendanceSettings::saveGlobalSettings(settings, precise));
    {
        AttendanceMainWindow window;
        window.findChild<QCheckBox*>(u"overtimeOffsetsMissingWorkCheckBox"_s)->setChecked(true);
    }
    expectEqual("unrelated change preserves exact minutes",
                AttendanceSettings::loadGlobalSettings(QSettings { }).targetOvertimeMinutes,
                95);

    settings.clear();
    const QDate saturday(2026, 6, 6);
    const auto weekendGroup = saturday.toString(Qt::ISODate);
    AttendanceRecord weekend;
    expectTrue("seed weekend slot", AttendanceSettings::saveRecord(settings, saturday, weekend));
    const auto v1 = activeSlotGroup(settings, weekendGroup);
    for (const auto& field : { u"/state"_s, u"/nextDay"_s, u"/dayType"_s, u"/allWorkIsOvertime"_s }) {
        settings.remove(v1 + field);
    }
    settings.setValue(u"metadata/storageVersion"_s, 1);
    expectTrue("upgrade v1 store", AttendanceSettings::migrateLegacyRecords(settings, { }));
    const auto original = AttendanceSettings::loadRecord(QSettings { }, saturday, { });
    expectTrue("v1 weekend keeps standard hours", original && !original->allWorkIsOvertime);
    weekend.allWorkIsOvertime = true;
    expectTrue("save weekend override", AttendanceSettings::saveRecord(settings, saturday, weekend));
    const auto savedWeekend = AttendanceSettings::loadRecord(QSettings { }, saturday, { });
    expectTrue("reopen weekend override", savedWeekend && savedWeekend->allWorkIsOvertime);
    expectFalse("reject weekday override", AttendanceSettings::saveRecord(settings, saturday.addDays(2), weekend));
    settings.setValue(activeSlotGroup(settings, weekendGroup) + u"/allWorkIsOvertime"_s, u"invalid"_s);
    settings.sync();
    const auto fallback = AttendanceSettings::loadRecord(QSettings { }, saturday, { });
    expectTrue("invalid weekend flag recovers previous slot", fallback && !fallback->allWorkIsOvertime);

    settings.clear();
    WorkSchedule custom;
    custom.workStartTime = QTime(8, 30);
    custom.workEndTime = QTime(17, 30);
    const QDate date(2026, 8, 31);
    const auto fresh = AttendanceRecords::createRecord(date, custom);
    expectTrue("prefill both times from schedule",
               fresh.arrivalTime == QTime(8, 30) && fresh.departureTime == QTime(17, 30));
    expectTrue("seed v2 slot", AttendanceSettings::saveRecord(settings, saturday, weekend));
    const auto v2 = activeSlotGroup(settings, weekendGroup);
    for (const auto& field : { u"/state"_s, u"/nextDay"_s, u"/dayType"_s }) {
        settings.remove(v2 + field);
    }
    settings.setValue(u"metadata/storageVersion"_s, 2);
    expectTrue("migrate v2 store", AttendanceSettings::migrateLegacyRecords(settings, custom));
    const auto old = AttendanceSettings::loadRecord(QSettings { }, saturday, custom);
    expectTrue("v2 override and snapshot preserved",
               old && old->allWorkIsOvertime && old->state == RecordState::Complete && !old->nextDay &&
                   old->schedule.workStartTime == QTime(9, 0));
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
               marked && marked->allWorkIsOvertime && !marked->needAverageCal && marked->dayType == DayType::Holiday);
    AttendanceRecords::setDayType(marker, saturday, DayType::Workday);
    expectTrue("adjusted weekend is workday", marker.needAverageCal && !marker.allWorkIsOvertime);

    const QDate futureDate(2026, 6, 1);
    settings.setValue(u"metadata/storageVersion"_s, 5);
    settings.setValue(u"2026-06-01/futureField"_s, 42);
    const auto keys = settings.allKeys();
    expectTrue("detect newer version", AttendanceSettings::hasNewerStorageVersion(settings));
    expectFalse("future settings protected", AttendanceSettings::saveGlobalSettings(settings, { }));
    expectFalse("future record protected", AttendanceSettings::saveRecord(settings, futureDate, { }));
    expectFalse("future delete protected", AttendanceSettings::removeRecord(settings, futureDate));
    expectFalse("future migration protected", AttendanceSettings::migrateLegacyRecords(settings, { }));
    expectTrue("future keys preserved",
               keys == settings.allKeys() && settings.value(u"2026-06-01/futureField"_s).toInt() == 42 &&
                   settings.value(u"metadata/storageVersion"_s).toInt() == 5);

    return failures == 0 ? 0 : 1;
}
