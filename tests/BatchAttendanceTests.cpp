#include "Settings/AttendanceSettings.h"
#include "Settings/BatchAttendance.h"
#include "TestSupport.h"

using namespace Qt::StringLiterals;
using namespace AttendanceSettings;
using namespace TestSupport;

namespace {
    void testDateSelection()
    {
        const QDate today(2024, 2, 28);
        BatchAttendance::Options options { .first = today.addDays(-2),
                                           .last = today.addDays(1),
                                           .arrival = QTime(9, 0),
                                           .departure = QTime(18, 0) };
        const auto safe = BatchAttendance::plan(options, today, { }, { });
        expect(safe && safe->size() == 2 && safe->lastKey() == today.addDays(-1), "exclude today and tomorrow");
        auto backfill = options;
        backfill.first = today.addDays(-4);
        const auto leaveDate = today.addDays(-2);
        AttendanceRecord leave { .arrivalTime = { }, .departureTime = { }, .state = RecordState::Marker };
        AttendanceRecords::setDayType(leave, leaveDate, DayType::Leave);
        const RecordRange data { .records = { { leaveDate, leave } } };
        const auto emptyDays = BatchAttendance::plan(backfill, today, { }, data);
        expect(emptyDays && emptyDays->keys() == QList<QDate> { today.addDays(-1) }, "skip weekends and leave markers");
        const auto future = BatchAttendance::plan(options, options.first, { }, { });
        expect(future && future->isEmpty(), "nothing to backfill on the first day");
        options.includeTodayAndFuture = true;
        const auto all = BatchAttendance::plan(options, today, { }, { });
        expect(all && all->size() == 4, "opt in to future complete records");
        options.includeTodayAndFuture = false;
        options.mode = BatchAttendance::Mode::Mark;
        options.marker = DayType::Holiday;
        const auto markers = BatchAttendance::plan(options, today, { }, { .corruptDates = { today } });
        expect(markers && markers->size() == 3 && markers->last().after.state == RecordState::Marker &&
                   markers->last().after.allWorkIsOvertime && !markers->last().after.arrivalTime.isValid(),
               "mark future holidays, protect corrupt dates");

        AttendanceRecord original;
        original.schedule.workStartTime = QTime(8, 30);
        original.needAverageCal = false;
        auto pending = original;
        pending.state = RecordState::Pending;
        pending.departureTime = { };
        const RecordRange existing {
            .records = { { options.first, original }, { today.addDays(-1), pending }, { today, original } }
        };
        options.mode = BatchAttendance::Mode::Modify;
        const auto unchanged = BatchAttendance::plan(options, today, { }, existing);
        expect(unchanged && unchanged->isEmpty(), "ignore unchanged and pending records");
        options.departure = QTime(1, 30);
        expect(!BatchAttendance::plan(options, today, { }, existing), "reject reversed shift");
        options.nextDay = true;
        const auto changes = BatchAttendance::plan(options, today, { }, existing);
        expect(changes && changes->size() == 1 && changes->first().before == original &&
                   changes->first().after.nextDay && changes->first().after.schedule == original.schedule &&
                   !changes->first().after.needAverageCal,
               "overwrite only times and preserve options");
        options.first = today.addDays(1);
        options.last = today;
        expect(!BatchAttendance::plan(options, today, { }, { }), "reject reversed dates");
        options.last = today.addDays(2);
        expect(!BatchAttendance::plan(options, today, { }, { }), "reject mixed months");
    }

    void testCalendarImport()
    {
        QSettings store;
        store.clear();
        const QDate first(2024, 6, 1);
        const QByteArray json = R"([{"date":"2024-06-01","type":"workday"},{"date":"2024-06-03","type":"holiday"}])";
        const auto calendar = BatchAttendance::parseCalendar(json);
        if (!calendar) {
            expect(false, "valid calendar");
            return;
        }
        auto invalid = json;
        invalid.replace("2024-06-03", "2024-06-01");
        expect(!BatchAttendance::parseCalendar(invalid), "duplicate date");
        invalid.replace("2024-06-01", "2024-06-31");
        expect(!BatchAttendance::parseCalendar(invalid), "invalid date");
        BatchAttendance history;
        expect(history.apply(store, BatchAttendance::calendarPlan(*calendar, store, { }, false)).written == 2,
               "import two markers");
        expect(punchIn(store, { first, QTime(9, 0) }, { }), "convert adjusted workday to a punch");
        const BatchAttendance::Calendar changes { { first, DayType::Rest }, { first.addDays(2), DayType::Rest } };
        expect(BatchAttendance::calendarPlan(changes, store, { }, false).isEmpty(), "skip existing dates");
        const auto plan = BatchAttendance::calendarPlan(changes, store, { }, true);
        expect(plan.size() == 1 && !plan.contains(first), "replace marker but not punch");
        expect(history.apply(store, plan).written == 1 && history.undo(store).written == 1, "undo imported change");
        const auto restored = loadRecord(QSettings { }, first.addDays(2), { });
        expect(restored && restored->dayType == DayType::Holiday, "restore previous marker");
    }

    void testCsvPreview()
    {
        QSettings store;
        store.clear();
        const QDate start(2024, 2, 29);
        const QDateTime now(QDate(2024, 3, 4), QTime(12, 0));
        const QByteArray header = "date,arrival,departure,nextDay\n";
        const QByteArray leap = "2024-02-29,22:00,02:30,1\n";
        WorkSchedule early;
        early.workStartTime = QTime(8, 0);
        const ShiftCycle cycle { .first = start, .last = start.addDays(5), .days = { early, std::nullopt } };
        const auto read = [&](const QByteArray& bytes) {
            return BatchAttendance::previewCsv(bytes, store, now, { }, cycle);
        };
        expect(!read(header + leap + leap), "refuse duplicates");
        expect(!read(header + "2023-02-29,09:00,18:00,0"), "reject bad leap date");
        expect(!read(header + "2024-02-29,22:00,06:00,0"), "no inferred overnight");
        expect(!read(header + "2024-02-29,08:00,09:00,1"), "no overlong shifts");
        expect(!read(header + leap + "\xff"), "invalid UTF8");
        expect(!read(QByteArray(BatchAttendance::MaxCsvBytes + 1, ' ')), "reject oversize CSV");
        expect(!read(header + leap + "2024-03-01,09:00,,0"), "no truncated rows");
        expect(punchIn(store, { start.addDays(1), QTime(9, 0) }, { }), "protect pending day");
        store.setValue(u"2024-03-02/slots/1/note"_s, u"orphan"_s);
        store.sync();
        const auto preview = read(
            header + leap +
            "2024-03-01,09:00,18:00,0\n2024-03-02,09:00,18:00,0\n2024-03-03,20:00,13:00,1\n2024-03-04,09:00,12:01,0");
        expect(preview && preview->skipped.size() == 4 && preview->changes.size() == 1 &&
                   preview->changes.value(start).after.schedule == early && preview->changes.value(start).after.nextDay,
               "skip pending, orphan and future departures");
        expect(loadRecord(store, start, { }) == std::unexpected(RecordReadError::Missing), "preview writes nothing");
    }

    void testPartialWriteAndUndo()
    {
        QSettings store;
        store.clear();
        const QDate first(2024, 2, 27), second(2024, 2, 28), third(2024, 2, 29);
        AttendanceRecord original;
        original.schedule.lunchBreakStart = QTime(12, 15);
        original.needAverageCal = false;
        auto changed = original;
        changed.departureTime = QTime(21, 0);
        expect(saveRecord(store, first, original), "seed custom record");
        BatchAttendance history;
        const BatchAttendance::Plan plan { { first, { .before = original, .after = changed } },
                                           { second, { .after = changed } },
                                           { third, { .after = changed } } };
        store.setValue(third.toString(Qt::ISODate) + u"/activeSlot", 0);
        const auto partial = history.apply(store, plan);
        expect(partial.written == 2 && partial.failed == third && history.latest().size() == 2,
               "remember only committed prefix");
        expect(history.apply(store, plan).written == 0 && history.latest().size() == 2,
               "failed first write preserves undo");
        expect(history.undo(store).written == 2 && history.latest().isEmpty(), "undo prefix");
        QSettings reopened;
        expect(loadRecord(reopened, first, { }) == original &&
                   loadRecord(reopened, second, { }) == std::unexpected(RecordReadError::Missing),
               "restore original schedule and delete added date");
        expect(removeRecord(store, third) && history.apply(store, plan).written == 3, "new batch");
        expect(saveRecord(store, second, original), "manual change");
        store.setValue(u"metadata/storageVersion"_s, CurrentStorageVersion + 1);
        expect(history.undo(store).failed == first && history.latest().size() == 3, "undo write failure permits retry");
        store.setValue(u"metadata/storageVersion"_s, CurrentStorageVersion);
        const auto undone = history.undo(store);
        expect(undone.written == 2 && undone.conflicts == QList<QDate> { second } &&
                   loadRecord(reopened, second, { }) == original,
               "skip manual changes");
    }
} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!isolateSettings(directory, u"BatchAttendanceTests"_s)) {
        return 1;
    }
    testDateSelection();
    testCalendarImport();
    testCsvPreview();
    testPartialWriteAndUndo();
    return failures == 0 ? 0 : 1;
}
