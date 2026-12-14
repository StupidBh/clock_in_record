#include "Attendance/AttendanceStatistics.h"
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
        const auto& total = report.totals;
        expect(total.overtimeMinutes == 60 && total.missingWorkMinutes == 60 && total.offsetMinutes == 60 &&
                   report.months[2].overtimeMinutes == 0,
               "offset within month only");
        expect(total.attendanceDays == 4 && total.workDays == 4 && total.pendingDays == 1 && report.unreadableDays == 1,
               "year boundaries and excluded dates");
        expect(report.peakWork == 960 && report.peakOvertime == 60 && report.months[1].actualWorkMinutes == 420,
               "independent peaks and leap day");
    }
} // namespace

int main()
{
    testYear();
    return failures ? 1 : 0;
}
