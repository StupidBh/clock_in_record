#include "Attendance/AttendanceStatistics.h"
#include "TestSupport.h"

using namespace TestSupport;

namespace {
    void testRosterAndReview()
    {
        using namespace AttendanceStatistics;
        const QDate first(2024, 6, 1);
        const ShiftCycle cycle { .first = first,
                                 .last = first.addDays(29),
                                 .days = { WorkSchedule { }, std::nullopt } };
        const auto plan = planMonth(buildMonthlyReport(first, { }, { }), first, { }, cycle);
        expect(plan.departures.size() == 15 && plan.departures.contains(first), "alternate shifts from Saturday");

        RecordRange data;
        auto& pending = data.records[first.addDays(1)];
        pending.state = RecordState::Pending;
        pending.departureTime = { };
        data.corruptDates.insert(first.addDays(2));
        auto& workday = data.records[first.addDays(3)];
        workday.state = RecordState::Marker;
        workday.arrivalTime = workday.departureTime = { };
        AttendanceRecords::setDayType(workday, first.addDays(3), DayType::Workday);
        auto holiday = workday;
        AttendanceRecords::setDayType(holiday, first.addDays(4), DayType::Holiday);
        data.records.insert(first.addDays(4), holiday);

        const auto today = first.addDays(6);
        const auto review = reviewMonth(data, first, today, cycle);
        expect(review.issues.keys() == QList<QDate> { first, first.addDays(1), first.addDays(2), first.addDays(3) },
               "past scheduled days and manual workdays, not holidays, rest days or today");
        expectEqual("pending and corrupt are not missing", review.missingDays, 2);
        expect(reviewMonth(data, first.addDays(4), today, cycle).issues.isEmpty(), "review start cutoff");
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
        const auto review = AttendanceStatistics::reviewMonth({ .records = records }, second, second);
        expect(review.issues.keys() == QList<QDate> { second } && !review.missingDays,
               "review includes adjacent shift but only flags dates inside selected month");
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

        day = { .arrivalTime = QTime(0, 0), .departureTime = QTime(2, 0) };
        auto& previous = records[first];
        previous.details.gaps = { { 1440, 1560 } };
        expect(shiftOverlaps(records, { first }).isEmpty(), "no conflict inside gap");
        previous.state = RecordState::Pending;
        previous.nextDay = false;
        previous.departureTime = { };
        previous.details.gaps = { { 1500, 1560 } };
        day.arrivalTime = QTime(0, 10);
        day.departureTime = QTime(0, 40);
        const auto conflicts = shiftOverlaps(records, { first });
        expect(conflicts.size() == 1 && conflicts.first().start == day.arrivalTime &&
                   conflicts.first().end == day.departureTime && !conflicts.first().pending,
               "closed overnight segment of an open day still conflicts");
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
        const RecordRange data { .records = records, .corruptDates = { QDate(2024, 2, 2), QDate(2025, 1, 1) } };
        const auto report = AttendanceStatistics::buildAnnualReport(2024, data, { .offsetEnabled = true });
        const auto quarter = AttendanceStatistics::sumMonths(std::span(report.months).first(3));
        expect(quarter.overtimeMinutes == 60 && quarter.missingWorkMinutes == 60 && quarter.unreadableDays == 1,
               "quarter preserves monthly settlement and corrupt days");
        const auto& total = report.totals;
        expect(total.overtimeMinutes == 60 && total.missingWorkMinutes == 60 && total.offsetMinutes == 60 &&
                   report.months[2].overtimeMinutes == 0,
               "offset within month only");
        expect(total.attendanceDays == 4 && total.workDays == 4 && total.pendingDays == 1 && total.unreadableDays == 1,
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
        const RecordRange data { .records = { { first, shortDay }, { first.addDays(1), marker } } };
        const auto report =
            buildMonthlyReport(first, data, { .mealEnabled = true, .offsetEnabled = true, .targetMinutesPerDay = 60 });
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
        const auto impossible = buildMonthlyReport(first, data, { .targetMinutesPerDay = 1440 });
        const auto targets = planMonth(impossible, first, { }).departures;
        expect(!targets.isEmpty() && !targets.last(), "unreachable quota");
    }
} // namespace

int main()
{
    testRosterAndReview();
    testShiftOverlaps();
    testYear();
    testProjections();
    return failures ? 1 : 0;
}
