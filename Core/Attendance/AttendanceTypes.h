#pragma once
#include <QDate>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QTime>
#include <optional>

[[nodiscard]] inline bool isWeekend(const QDate& date)
{
    return date.dayOfWeek() == Qt::Saturday || date.dayOfWeek() == Qt::Sunday;
}

struct WorkSchedule
{
    QTime workStartTime { 9, 0 };     // 标准上班时间
    QTime workEndTime { 18, 0 };      // 标准下班时间
    QTime lunchBreakStart { 12, 30 }; // 午餐开始时间
    QTime lunchBreakEnd { 13, 30 };   // 午餐结束时间
    QTime dinnerBreakStart { 18, 0 }; // 晚餐开始时间
    QTime dinnerBreakEnd { 18, 30 };  // 晚餐结束时间
    QTime mealSubsidyTime { 21, 0 };  // 餐补起算时间

    bool operator==(const WorkSchedule&) const = default;
};

enum class DayType
{
    Automatic,
    Workday,
    Rest,
    Holiday,
    Leave
};
enum class RecordState
{
    Complete,
    Pending,
    Marker
};

[[nodiscard]] inline bool isWorkday(const QDate date, const DayType type)
{
    return type == DayType::Automatic ? !isWeekend(date) : type == DayType::Workday;
}

// Half-open intervals measured from midnight on the arrival date.
struct MinuteRange
{
    int start;
    int end;
    bool operator==(const MinuteRange&) const = default;
};

struct DayDetails
{
    static constexpr int MaxIntervals = 32;
    static constexpr int MaxNoteLength = 500;
    static constexpr int MaxTags = 16;
    static constexpr int MaxTagLength = 32;

    QList<MinuteRange> gaps; // Each departure and subsequent return, in chronological order.
    QList<MinuteRange> leave;
    QString note;
    QStringList tags;
    bool operator==(const DayDetails&) const = default;
};

struct AttendanceRecord
{
    WorkSchedule schedule;
    bool needAverageCal = true;
    bool allWorkIsOvertime = false;
    QTime arrivalTime { 9, 0 };
    QTime departureTime { 18, 0 };
    DayType dayType = DayType::Automatic;
    RecordState state = RecordState::Complete;
    bool nextDay = false;
    DayDetails details;
    bool operator==(const AttendanceRecord&) const = default;
};

struct RecordRange
{
    QMap<QDate, AttendanceRecord> records;
    QSet<QDate> corruptDates;
};

struct ShiftCycle
{
    QDate first, last;
    // Null entries are rest days. Working entries are snapshots, not template names.
    QList<std::optional<WorkSchedule>> days;
    bool operator==(const ShiftCycle&) const = default;

    [[nodiscard]] bool covers(const QDate date) const { return !days.isEmpty() && date >= first && date <= last; }
};

namespace AttendanceRecords {
    [[nodiscard]] AttendanceRecord createRecord(const QDate& date, const WorkSchedule& schedule);
    [[nodiscard]] AttendanceRecord planned(QDate date,
                                           const WorkSchedule& defaults,
                                           const ShiftCycle& cycle,
                                           const AttendanceRecord* stored = nullptr);
    void setDayType(AttendanceRecord& record, QDate date, DayType type);
    [[nodiscard]] bool validIntervals(const AttendanceRecord& record);
    [[nodiscard]] QList<MinuteRange> punchIntervals(const AttendanceRecord& record);
    [[nodiscard]] bool validRecord(QDate date, const AttendanceRecord& record);
}

// 工作时间计算结果
struct WorkTimeResult
{
    int actualWorkMinutes = 0;   // 实际工作时间（分钟）
    int standardWorkMinutes = 0; // 标准工作时间（分钟）
    int lateMinutes = 0;         // 迟到时间（分钟）
    int earlyLeaveMinutes = 0;   // 早退时间（分钟）
    int overtimeMinutes = 0;     // 加班时间（分钟）
    int missingWorkMinutes = 0;  // 标准工作时段内缺少的工作时间（分钟）
    int totalBreakMinutes = 0;   // 总休息时间（分钟）
    int leaveMinutes = 0;
};
