#include "Attendance/AttendanceTypes.h"
#include "Attendance/WorkTimeCalculator.h"

namespace AttendanceRecords {
    AttendanceRecord createRecord(const QDate& date, const WorkSchedule& schedule)
    {
        AttendanceRecord record { .schedule = schedule };
        record.arrivalTime = schedule.workStartTime;
        record.departureTime = schedule.workEndTime;
        setDayType(record, date, DayType::Automatic);
        return record;
    }

    WorkSchedule scheduleForPunch(const AttendanceRecord& record, const WorkSchedule& current)
    {
        return record.state == RecordState::Marker ? current : record.schedule;
    }

    void setDayType(AttendanceRecord& record, QDate date, DayType type)
    {
        record.dayType = type;
        record.needAverageCal = isWorkday(date, type);
        record.allWorkIsOvertime = type == DayType::Holiday || type == DayType::Rest;
    }

    bool validRecord(QDate date, const AttendanceRecord& record)
    {
        if (!WorkTimeCalculator::hasValidSchedule(record.schedule) || record.dayType < DayType::Automatic ||
            record.dayType > DayType::Leave || (record.allWorkIsOvertime && isWorkday(date, record.dayType))) {
            return false;
        }
        if (record.state == RecordState::Marker) {
            return record.dayType != DayType::Automatic && !record.arrivalTime.isValid() &&
                   !record.departureTime.isValid() && !record.nextDay;
        }
        if (record.state == RecordState::Pending) {
            return record.dayType != DayType::Leave && record.arrivalTime.isValid() &&
                   !record.departureTime.isValid() && !record.nextDay;
        }
        return WorkTimeCalculator::hasValidAttendanceRange(record);
    }

} // namespace AttendanceRecords
