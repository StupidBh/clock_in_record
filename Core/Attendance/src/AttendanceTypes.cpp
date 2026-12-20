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

    AttendanceRecord
        planned(QDate date, const WorkSchedule& defaults, const ShiftCycle& cycle, const AttendanceRecord* stored)
    {
        if (stored && stored->state != RecordState::Marker) {
            return *stored;
        }
        auto record = stored ? *stored : createRecord(date, defaults);
        record.schedule = defaults;
        if (cycle.covers(date)) {
            const auto& entry = cycle.days.at(cycle.first.daysTo(date) % cycle.days.size());
            if (entry) {
                record.schedule = *entry;
            }
            if (record.dayType == DayType::Automatic) {
                setDayType(record, date, entry ? DayType::Workday : DayType::Rest);
            }
        }
        if (!stored) {
            record.arrivalTime = record.schedule.workStartTime;
            record.departureTime = record.schedule.workEndTime;
        }
        return record;
    }

    void setDayType(AttendanceRecord& record, QDate date, DayType type)
    {
        record.dayType = type;
        record.needAverageCal = isWorkday(date, type);
        record.allWorkIsOvertime = type == DayType::Holiday || type == DayType::Rest;
    }

    bool validIntervals(const AttendanceRecord& record)
    {
        const auto& [gaps, leave, note, tags] = record.details;
        if (gaps.size() > 32 || leave.size() > 32 ||
            (record.state == RecordState::Marker && (!gaps.isEmpty() || !leave.isEmpty())) ||
            (record.allWorkIsOvertime && !leave.isEmpty())) {
            return false;
        }
        const int arrival = record.arrivalTime.msecsSinceStartOfDay() / 60000;
        const int limit = record.state == RecordState::Pending
                              ? arrival + 1440
                              : record.departureTime.msecsSinceStartOfDay() / 60000 + (record.nextDay ? 1440 : 0);
        int cursor = arrival;
        for (const auto [start, end] : gaps) {
            if (start <= cursor || end <= start || end >= limit) {
                return false;
            }
            cursor = end;
        }
        cursor = record.schedule.workStartTime.msecsSinceStartOfDay() / 60000;
        for (const auto [start, end] : leave) {
            if (start < cursor || end <= start || end > record.schedule.workEndTime.msecsSinceStartOfDay() / 60000) {
                return false;
            }
            cursor = end;
        }
        return true;
    }

    QList<MinuteRange> punchIntervals(const AttendanceRecord& record)
    {
        QList<MinuteRange> spans;
        if (record.state == RecordState::Marker) {
            return spans;
        }
        int cursor = record.arrivalTime.msecsSinceStartOfDay() / 60000;
        for (const auto [start, end] : record.details.gaps) {
            spans.append({ cursor, start });
            cursor = end;
        }
        const int last = record.state == RecordState::Pending
                             ? record.arrivalTime.msecsSinceStartOfDay() / 60000 + 1440
                             : record.departureTime.msecsSinceStartOfDay() / 60000 + (record.nextDay ? 1440 : 0);
        spans.append({ cursor, last });
        return spans;
    }

    bool validRecord(QDate date, const AttendanceRecord& record)
    {
        if (!WorkTimeCalculator::hasValidSchedule(record.schedule) || record.dayType < DayType::Automatic ||
            record.dayType > DayType::Leave || (record.allWorkIsOvertime && isWorkday(date, record.dayType))) {
            return false;
        }
        const auto& details = record.details;
        if (!validIntervals(record) || details.note.size() > 500 || details.note.contains(u'\n') ||
            details.note.contains(u'\r') || details.tags.size() > 16) {
            return false;
        }
        for (const auto& tag : details.tags) {
            if (tag.trimmed().isEmpty() || tag != tag.trimmed() || tag.size() > 32 || tag.contains(u',') ||
                tag.contains(u'，') || tag.contains(u'\n') || tag.contains(u'\r') || details.tags.count(tag) > 1) {
                return false;
            }
        }
        if (record.state == RecordState::Marker) {
            return (record.dayType != DayType::Automatic || details != DayDetails { }) &&
                   !record.arrivalTime.isValid() && !record.departureTime.isValid() && !record.nextDay;
        }
        if (record.state == RecordState::Pending) {
            return record.dayType != DayType::Leave && record.arrivalTime.isValid() &&
                   !record.departureTime.isValid() && !record.nextDay;
        }
        return WorkTimeCalculator::hasValidAttendanceRange(record);
    }

} // namespace AttendanceRecords
