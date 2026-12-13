#pragma once
#include "Attendance/AttendanceTypes.h"
#include "Attendance/MonthlyStatisticsCalculator.h"

#include <QDate>
#include <QDateTime>
#include <QMap>
#include <QSet>
#include <QSettings>

#include <expected>

namespace AttendanceSettings {
    struct GlobalSettings
    {
        WorkSchedule schedule;
        bool mealSubsidyEnabled = true;
        bool overtimeOffsetsMissingWork = false;
        int targetOvertimeMinutes = 150;
        bool requiresRepair = false;

        [[nodiscard]] MonthlyRules monthlyRules() const
        {
            return { mealSubsidyEnabled, overtimeOffsetsMissingWork, targetOvertimeMinutes };
        }
    };

    [[nodiscard]] bool hasNewerStorageVersion(const QSettings& settings);
    [[nodiscard]] GlobalSettings loadGlobalSettings(const QSettings& settings);
    [[nodiscard]] bool saveGlobalSettings(QSettings& settings, const GlobalSettings& globalSettings);

    enum class RecordReadError
    {
        Missing,
        Corrupt,
        UnsupportedDate
    };
    using RecordReadResult = std::expected<AttendanceRecord, RecordReadError>;

    struct RecordRange
    {
        QMap<QDate, AttendanceRecord> records;
        QSet<QDate> corruptDates;
    };

    [[nodiscard]] RecordRange loadRange(const QSettings& settings,
                                        QDate first,
                                        QDate last,
                                        const WorkSchedule& fallback,
                                        QDate exclude = { });
    [[nodiscard]] RecordRange
        loadMonth(const QSettings& settings, QDate month, const WorkSchedule& fallback, QDate exclude = { });

    [[nodiscard]] bool hasRecord(const QSettings& settings, const QDate& date);
    [[nodiscard]] AttendanceRecord createRecord(const QDate& date, const WorkSchedule& schedule);
    void setDayType(AttendanceRecord& record, QDate date, DayType type);
    [[nodiscard]] bool punchIn(QSettings& settings, QDateTime now, const WorkSchedule& schedule);
    [[nodiscard]] bool punchOut(QSettings& settings, QDate date, QDateTime now);
    [[nodiscard]] RecordReadResult
        loadRecord(const QSettings& settings, const QDate& date, const WorkSchedule& scheduleFallback);
    [[nodiscard]] bool saveRecord(QSettings& settings, const QDate& date, const AttendanceRecord& record);
    [[nodiscard]] bool removeRecord(QSettings& settings, const QDate& date);
    [[nodiscard]] bool migrateLegacyRecords(QSettings& settings, const WorkSchedule& currentSchedule);
} // namespace AttendanceSettings
