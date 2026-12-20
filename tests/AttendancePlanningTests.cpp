#include "Attendance/AttendanceStatistics.h"
#include "Settings/BatchAttendance.h"
#include <iostream>

namespace {
    int failures = 0;

    void expect(bool ok, const char* label)
    {
        if (!ok) {
            ++failures;
            std::cerr << label << '\n';
        }
    }

    void testBatch()
    {
        const QDate today(2024, 2, 28);
        BatchAttendance::Options options { .first = today.addDays(-2),
                                           .last = today.addDays(1),
                                           .arrival = QTime(9, 0),
                                           .departure = QTime(18, 0) };
        const auto safe = BatchAttendance::plan(options, today, { }, { }, { });
        expect(safe && safe->size() == 2 && safe->lastKey() == today.addDays(-1), "exclude today and tomorrow");
        expect(BatchAttendance::plan(options, options.first, { }, { }, { })->isEmpty(), "first day and future month");
        options.includeTodayAndFuture = true;
        expect(BatchAttendance::plan(options, today, { }, { }, { })->size() == 4, "opt in to future complete records");
        options.includeTodayAndFuture = false;
        options.mode = BatchAttendance::Mode::Mark;
        options.marker = DayType::Holiday;
        const auto markers = BatchAttendance::plan(options, today, { }, { }, { today });
        expect(markers && markers->size() == 3 && markers->last().after.state == RecordState::Marker &&
                   markers->last().after.allWorkIsOvertime && !markers->last().after.arrivalTime.isValid(),
               "mark future holidays, protect corrupt dates");
        AttendanceRecord original;
        original.schedule.workStartTime = QTime(8, 30);
        original.needAverageCal = false;
        AttendanceRecord pending = original;
        pending.state = RecordState::Pending;
        pending.departureTime = { };
        const QMap<QDate, AttendanceRecord> existing { { options.first, original },
                                                       { today.addDays(-1), pending },
                                                       { today, original } };
        options.mode = BatchAttendance::Mode::Modify;
        expect(BatchAttendance::plan(options, today, { }, existing, { })->isEmpty(),
               "ignore unchanged and pending records");
        options.departure = QTime(1, 30);
        expect(!BatchAttendance::plan(options, today, { }, existing, { }), "reject reversed shift");
        options.nextDay = true;
        const auto changes = BatchAttendance::plan(options, today, { }, existing, { });
        expect(changes && changes->size() == 1 && changes->first().before == original &&
                   changes->first().after.nextDay && changes->first().after.schedule == original.schedule &&
                   !changes->first().after.needAverageCal,
               "overwrite only times and preserve options");
        options.first = today.addDays(1);
        options.last = today;
        expect(!BatchAttendance::plan(options, today, { }, { }, { }), "reject reversed dates");
        options.last = today.addDays(2);
        expect(!BatchAttendance::plan(options, today, { }, { }, { }), "reject mixed months");
    }

    void testShiftOverlaps()
    {
        using AttendanceStatistics::shiftOverlaps;
        const QDate first(2024, 12, 31), second(2025, 1, 1);
        AttendanceRecord night;
        night.arrivalTime = QTime(22, 0);
        night.departureTime = QTime(10, 0);
        night.nextDay = true;
        QMap<QDate, AttendanceRecord> records { { first, night }, { second, { } } };
        const auto both = shiftOverlaps(records, { first, second });
        expect(both.size() == 1 && both.first().date == second && both.first().start == QTime(9, 0) &&
                   both.first().end == QTime(10, 0) && !both.first().pending,
               "cross-year overlap appears once");
        expect(shiftOverlaps(records, { second.addDays(1) }).isEmpty(), "ignore unchanged shifts");
        auto& day = records[second];
        day.departureTime = QTime(9, 15);
        expect(shiftOverlaps(records, { first }).value(0).end == QTime(9, 15), "overlap ends at earlier departure");
        day.nextDay = true;
        day.departureTime = QTime(9, 0);
        expect(shiftOverlaps(records, { second }).value(0).end == QTime(10, 0), "next shift lasts 24 hours");
        day.arrivalTime = QTime(10, 0);
        expect(shiftOverlaps(records, { first }).isEmpty(), "touching endpoints do not overlap");
        day = { };
        day.state = RecordState::Marker;
        day.dayType = DayType::Holiday;
        day.arrivalTime = day.departureTime = { };
        expect(shiftOverlaps(records, { second }).isEmpty(), "marker is not attendance");
        day.state = RecordState::Pending;
        day.arrivalTime = QTime(9, 59);
        const auto draft = shiftOverlaps(records, { first });
        expect(draft.size() == 1 && draft.first().pending, "pending start before prior departure");
    }

    void testYear()
    {
        AttendanceRecord extra;
        extra.departureTime = QTime(19, 30);
        AttendanceRecord missing;
        missing.arrivalTime = QTime(10, 0);
        AttendanceRecord pending;
        pending.state = RecordState::Pending;
        pending.departureTime = { };
        const QMap<QDate, AttendanceRecord> records {
            { QDate(2023, 12, 31), extra }, { QDate(2024, 1, 1), extra },   { QDate(2024, 2, 29), missing },
            { QDate(2024, 3, 1), extra },   { QDate(2024, 3, 2), missing }, { QDate(2024, 12, 31), pending }
        };
        const auto report = AttendanceStatistics::buildAnnualReport(2024,
                                                                    records,
                                                                    { QDate(2024, 2, 2), QDate(2025, 1, 1) },
                                                                    { .offsetEnabled = true });
        const auto quarter = AttendanceStatistics::sumMonths(std::span(report.months).first(3));
        expect(quarter.overtimeMinutes == 60 && quarter.missingWorkMinutes == 60 && quarter.unreadableDays == 1,
               "quarter preserves monthly settlement and corrupt days");
        const auto& total = report.totals;
        expect(total.overtimeMinutes == 60 && total.missingWorkMinutes == 60 && total.offsetMinutes == 60 &&
                   report.months[2].overtimeMinutes == 0,
               "offset within month only");
        expect(total.attendanceDays == 4 && total.workDays == 4 && total.pendingDays == 1 && report.unreadableDays == 1,
               "year boundaries and excluded dates");
        expect(report.peakWork == 960 && report.peakOvertime == 60 && report.months[1].actualWorkMinutes == 420,
               "independent peaks and leap day");
    }

    void testProjections()
    {
        using namespace AttendanceStatistics;
        const QDate first(2024, 2, 26);
        AttendanceRecord shortDay;
        shortDay.arrivalTime = QTime(10, 0);
        auto marker = AttendanceRecords::createRecord(first, { });
        marker.state = RecordState::Marker;
        marker.arrivalTime = marker.departureTime = { };
        AttendanceRecords::setDayType(marker, first.addDays(1), DayType::Holiday);
        const QMap<QDate, AttendanceRecord> records { { first, shortDay }, { first.addDays(1), marker } };
        const auto report = buildMonthlyReport(first, records, { }, { true, true, 60 });
        const auto plan = planMonth(report, first, { });
        expect(plan.departures.size() == 2 && plan.targetMinutes == 180 && plan.perDay == 120 &&
                   plan.departures.last() == 1230,
               "include leap day, exclude holiday, account for previous deficit and dinner");
        expect(planMonth(report, first.addDays(4), { }).departures.isEmpty(), "no days left");
        const auto scenario = simulate(report, first, { }, 1260);
        expect(scenario && scenario->day.countsMeal && scenario->totals.attendanceDays == 1 &&
                   scenario->totals.overtimeMinutes == 90 && report.totals.missingWorkMinutes == 60,
               "replace existing shift without mutating source");
        expect(!simulate(report, first, { }, 600) && !simulate(report, first, { }, 2041), "invalid departure");
        const auto overnight = simulate(report, first, { }, 1500);
        expect(overnight && overnight->day.record.nextDay, "simulate next day");
        const auto impossible = buildMonthlyReport(first, records, { }, { false, false, 1440 });
        expect(!planMonth(impossible, first, { }).departures.last(), "unreachable quota");
    }
} // namespace

int main()
{
    testBatch();
    testShiftOverlaps();
    testYear();
    testProjections();
    return failures ? 1 : 0;
}
