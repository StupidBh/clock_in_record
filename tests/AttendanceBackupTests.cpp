#include "Settings/AttendanceBackup.h"
#include "Settings/BatchAttendance.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <iostream>

using namespace Qt::StringLiterals;
using namespace AttendanceBackup;

namespace {
    int failures = 0;

    void expect(bool ok, const char* label)
    {
        if (!ok) {
            ++failures;
            std::cerr << label << '\n';
        }
    }

    void testHistory()
    {
        QSettings store;
        store.clear();
        const QDate first(2024, 2, 27), second(2024, 2, 28), third(2024, 2, 29);
        AttendanceRecord original;
        original.schedule.lunchBreakStart = QTime(12, 15);
        original.needAverageCal = false;
        auto changed = original;
        changed.departureTime = QTime(21, 0);
        expect(AttendanceSettings::saveRecord(store, first, original), "seed custom record");
        BatchAttendance history;
        BatchAttendance::Plan plan { { first, { original, changed } },
                                     { second, { std::nullopt, changed } },
                                     { third, { std::nullopt, changed } } };
        store.setValue(third.toString(Qt::ISODate) + u"/activeSlot", 0);
        const auto partial = history.apply(store, plan);
        expect(partial.written == 2 && partial.failed == third && history.latest().size() == 2,
               "remember only committed prefix");
        expect(history.apply(store, plan).written == 0 && history.latest().size() == 2,
               "failed first write preserves undo");
        expect(history.undo(store).written == 2 && history.latest().isEmpty(), "undo prefix");
        QSettings reopened;
        expect(AttendanceSettings::loadRecord(reopened, first, { }) == original &&
                   !AttendanceSettings::hasRecord(reopened, second),
               "restore original schedule and delete added date");
        expect(AttendanceSettings::removeRecord(store, third) && history.apply(store, plan).written == 3, "new batch");
        expect(AttendanceSettings::saveRecord(store, second, original), "manual change");
        store.setValue(u"metadata/storageVersion"_s, 99);
        expect(history.undo(store).failed == first && history.latest().size() == 3, "undo write failure permits retry");
        store.setValue(u"metadata/storageVersion"_s, AttendanceSettings::CurrentStorageVersion);
        const auto undone = history.undo(store);
        expect(undone.written == 2 && undone.conflicts == QList<QDate> { second } &&
                   AttendanceSettings::loadRecord(reopened, second, { }) == original,
               "skip manual changes");
    }

    int writesBeforeError = -1;

    bool readStore(QIODevice& file, QSettings::SettingsMap& values)
    {
        QDataStream stream(&file);
        stream >> values;
        return stream.status() == QDataStream::Ok;
    }

    bool writeStore(QIODevice& file, const QSettings::SettingsMap& values)
    {
        if (writesBeforeError >= 0 && writesBeforeError-- == 0) {
            return false;
        }
        QDataStream stream(&file);
        stream << values;
        return stream.status() == QDataStream::Ok;
    }

    void testRestoreWriteFailure(const QTemporaryDir& dir)
    {
        const auto format = QSettings::registerFormat(u"fault"_s, readStore, writeStore);
        const QDate first(2026, 6, 1), second(2026, 6, 2), removed(2026, 6, 3);
        // Fail once during staging or publication, the reminder update, or the final deletion.
        for (int write = 0; write < 8; ++write) {
            const auto file = dir.filePath(u"store-%1.fault"_s.arg(write));
            const auto safety = dir.filePath(u"safety-%1.json"_s.arg(write));
            Snapshot original;
            original.records = { { first, { } }, { removed, { } } };
            auto target = original;
            target.records[first].departureTime = QTime(21, 0);
            target.records[second].departureTime = QTime(20, 0);
            target.records.remove(removed);
            target.settings.targetOvertimeMinutes = 80;
            target.reminders = true;
            {
                QSettings store(file, format);
                store.setFallbacksEnabled(false);
                store.beginGroup(u"isolated"_s);
                for (const auto& date : { first, removed }) {
                    expect(AttendanceSettings::saveRecord(store, date, { }), "seed restore fault fixture");
                }
                writesBeforeError = write;
                const auto status = restore(store, original, target, safety);
                expect(writesBeforeError == -1 && !status && status.error().contains(u"已回退"),
                       "transient failure triggers verified rollback");
                writesBeforeError = -1;
                expect(capture(store) == original && AttendanceBackup::read(safety) == original,
                       "rollback keeps the original snapshot and safety file");
            }
            QSettings reopened(file, format);
            expect(reopened.childGroups() == QStringList { u"isolated"_s }, "rollback uses the same group");
            reopened.beginGroup(u"isolated"_s);
            expect(capture(reopened) == original, "rollback survives reopening");
        }
    }

    void testBackup(const QTemporaryDir& dir)
    {
        QSettings store;
        store.clear();
        const QDate first(2024, 2, 29), second(2024, 12, 31), third(2025, 1, 1), extra(2025, 1, 2);
        Snapshot local;
        local.settings.targetOvertimeMinutes = 91;
        local.settings.schedule.workStartTime = QTime(8, 45);
        local.settings.mealSubsidyEnabled = false;
        local.settings.overtimeOffsetsMissingWork = true;
        local.reminders = true;
        AttendanceRecord night;
        night.nextDay = true;
        night.departureTime = QTime(0, 15);
        night.schedule.dinnerBreakEnd = QTime(18, 45);
        night.needAverageCal = false;
        auto pending = AttendanceRecords::createRecord(second, { });
        pending.state = RecordState::Pending;
        pending.departureTime = { };
        auto holiday = AttendanceRecords::createRecord(third, { });
        AttendanceRecords::setDayType(holiday, third, DayType::Holiday);
        holiday.state = RecordState::Marker;
        holiday.arrivalTime = { };
        holiday.departureTime = { };
        local.records = { { first, night }, { second, pending }, { third, holiday } };
        expect(AttendanceSettings::saveGlobalSettings(store, local.settings), "save settings");
        store.setValue(u"tray/reminders"_s, true);
        for (const auto& [date, record] : local.records.asKeyValueRange()) {
            expect(AttendanceSettings::saveRecord(store, date, record), "save backup records");
        }
        const auto path = dir.filePath(u"完整.json"_s);
        expect(capture(store) == local && AttendanceBackup::write(path, local) && AttendanceBackup::read(path) == local,
               "full round trip");
        Snapshot early;
        early.records[first.addDays(1)].arrivalTime = QTime(0, 5);
        const auto merged = preview(local, early, { });
        expect(merged.overlaps.size() == 1 && merged.overlaps.first().date == first.addDays(1) &&
                   merged.overlaps.first().end == QTime(0, 15),
               "merge warns about local night and incoming early shift");
        expect(preview(local, early, { .mode = Mode::Full }).overlaps.isEmpty(),
               "full restore removes the conflicting night");
        Snapshot incoming;
        incoming.records = { { first, { } }, { third, { } }, { extra, { } } };
        const auto missing = preview(local, incoming, { });
        expect(missing.added == 1 && missing.replaced == 0 && missing.result.records[first] == night &&
                   missing.result.settings == local.settings,
               "only missing");
        const auto range = preview(local, incoming, { Mode::Range, first, second, { } });
        expect(range.added == 0 && range.replaced == 1 && range.result.records[second] == pending &&
                   range.result.records[third] == holiday,
               "range keeps absent dates");
        const auto chosen = preview(local, incoming, { Mode::Selected, { }, { }, { third } });
        expect(chosen.added == 1 && chosen.replaced == 1 && chosen.result.records[first] == night &&
                   chosen.result.records[third] == AttendanceRecord { },
               "manual conflict");
        const auto full = preview(local, incoming, { .mode = Mode::Full });
        expect(full.added == 1 && full.removed == 1 && full.replaced == 2 && full.result == incoming,
               "full preview counts");
        const auto safety = dir.filePath(u"before.json"_s);
        expect(!restore(store, local, incoming, dir.filePath(u"missing/before.json"_s)) && capture(store) == local,
               "no write without emergency copy");
        expect(!restore(store, incoming, local, safety) && !QFile::exists(safety), "reject stale preview");
        expect(restore(store, local, full.result, safety) && AttendanceBackup::read(safety) == local,
               "restore with safety copy");
        QSettings reopened;
        expect(capture(reopened) == incoming, "reopen replaced data");
        const auto original = AttendanceBackup::read(safety);
        expect(original && restore(reopened, incoming, *original, dir.filePath(u"after.json"_s)) &&
                   capture(store) == local,
               "recover previous settings and all states");
        store.setValue(extra.toString(Qt::ISODate) + u"/activeSlot", 1);
        expect(!capture(store) && !restore(store, local, incoming, dir.filePath(u"blocked.json"_s)),
               "refuse incomplete snapshots");
        store.clear();
        store.setValue(u"metadata/storageVersion"_s, 99);
        expect(!capture(store), "protect newer version");
        QFile file(path);
        expect(file.open(QIODevice::ReadOnly), "read fixture");
        const auto root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        auto tampered = root;
        tampered[u"records"_s] = QJsonArray { };
        expect(file.open(QIODevice::WriteOnly), "tamper with backup");
        file.write(QJsonDocument(tampered).toJson());
        file.close();
        expect(!AttendanceBackup::read(path), "checksum detects removed rows");
        const auto reject = [&](QJsonObject object, const char* label, bool valid = false) {
            object.remove(u"sha256"_s);
            object.insert(
                u"sha256"_s,
                QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),
                                                             QCryptographicHash::Sha256)
                                        .toHex()));
            expect(file.open(QIODevice::WriteOnly), "write fixture");
            file.write(QJsonDocument(object).toJson());
            file.close();
            expect(AttendanceBackup::read(path).has_value() == valid, label);
        };
        auto copy = root;
        copy.insert(u"backupVersion"_s, 4);
        reject(copy, "unknown backup version");
        copy[u"backupVersion"_s] = 2;
        copy[u"storageVersion"_s] = 4;
        reject(copy, "v2 backup accepted", true);
        copy[u"backupVersion"_s] = 1;
        copy[u"storageVersion"_s] = 3;
        QJsonArray legacy;
        for (const auto& entry : root[u"records"_s].toArray()) {
            auto item = entry.toObject();
            item.remove(u"details"_s);
            legacy.append(item);
        }
        copy[u"records"_s] = legacy;
        reject(copy, "legacy backup accepted", true);
        copy = root;
        auto rows = copy[u"records"_s].toArray();
        if (rows.isEmpty()) {
            expect(false, "expected records");
            return;
        }
        rows.append(rows.first().toObject());
        copy[u"records"_s] = rows;
        reject(copy, "duplicate date");
        rows.removeLast();
        auto row = rows.first().toObject();
        row.remove(u"allWorkIsOvertime"_s);
        rows[0] = row;
        copy[u"records"_s] = rows;
        reject(copy, "missing false flag");
        row[u"allWorkIsOvertime"_s] = false;
        row[u"nextDay"_s] = false;
        rows[0] = row;
        copy[u"records"_s] = rows;
        reject(copy, "invalid shift");
        expect(file.open(QIODevice::WriteOnly), "truncate fixture");
        file.write("{");
        file.close();
        expect(!AttendanceBackup::read(path), "interrupted file");
    }
} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return 1;
    }
    QCoreApplication::setOrganizationName(u"AttendanceAppTests"_s);
    QCoreApplication::setApplicationName(u"AttendanceBackupTests"_s);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    testHistory();
    testBackup(dir);
    testRestoreWriteFailure(dir);
    return failures ? 1 : 0;
}
