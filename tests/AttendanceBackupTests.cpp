#include "Settings/AttendanceSettings.h"
#include "Settings/BatchAttendance.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <iostream>

using namespace Qt::StringLiterals;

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
    return failures ? 1 : 0;
}
