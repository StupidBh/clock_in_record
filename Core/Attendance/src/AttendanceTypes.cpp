#include "Attendance/AttendanceTypes.h"
#include "Attendance/WorkTimeCalculator.h"

namespace {
    // A pending shift has no departure yet, but cannot extend beyond 24 hours.
    int shiftLimit(const AttendanceRecord& record)
    {
        if (record.state == RecordState::Pending) {
            return record.arrivalTime.msecsSinceStartOfDay() / 60000 + 1440;
        }
        return record.departureTime.msecsSinceStartOfDay() / 60000 + (record.nextDay ? 1440 : 0);
    }
} // namespace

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
        planned(const QDate date, const WorkSchedule& defaults, const ShiftCycle& cycle, const AttendanceRecord* stored)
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

    void setDayType(AttendanceRecord& record, const QDate date, const DayType type)
    {
        record.dayType = type;
        record.needAverageCal = isWorkday(date, type);
        record.allWorkIsOvertime = type == DayType::Holiday || type == DayType::Rest;
    }

    bool validIntervals(const AttendanceRecord& record)
    {
        const auto& [gaps, leave, note, tags] = record.details;
        if (gaps.size() > DayDetails::MaxIntervals || leave.size() > DayDetails::MaxIntervals ||
            (record.state == RecordState::Marker && (!gaps.isEmpty() || !leave.isEmpty())) ||
            (record.allWorkIsOvertime && !leave.isEmpty())) {
            return false;
        }
        const int limit = shiftLimit(record);
        int cursor = record.arrivalTime.msecsSinceStartOfDay() / 60000;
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
            spans.append({ .start = cursor, .end = start });
            cursor = end;
        }
        spans.append({ .start = cursor, .end = shiftLimit(record) });
        return spans;
    }

    bool validRecord(const QDate date, const AttendanceRecord& record)
    {
        if (!WorkTimeCalculator::hasValidSchedule(record.schedule) || record.dayType < DayType::Automatic ||
            record.dayType > DayType::Leave || (record.allWorkIsOvertime && isWorkday(date, record.dayType))) {
            return false;
        }
        const auto& details = record.details;
        if (!validIntervals(record) || details.note.size() > DayDetails::MaxNoteLength ||
            details.note.contains(u'\n') || details.note.contains(u'\r') || details.tags.size() > DayDetails::MaxTags) {
            return false;
        }
        for (const auto& tag : details.tags) {
            if (tag.trimmed().isEmpty() || tag != tag.trimmed() || tag.size() > DayDetails::MaxTagLength ||
                tag.contains(u',') || tag.contains(u'，') || tag.contains(u'\n') || tag.contains(u'\r') ||
                details.tags.count(tag) > 1) {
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
