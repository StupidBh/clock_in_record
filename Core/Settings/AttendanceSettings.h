#pragma once
#include "Attendance/AttendanceStatistics.h"
#include "Settings/PersonalPlan.h"

#include <QDate>
#include <QDateTime>
#include <QMap>
#include <QSet>
#include <QSettings>

#include <expected>
#include <functional>

namespace AttendanceSettings {
    inline constexpr int CurrentStorageVersion = 5;

    struct GlobalSettings
    {
        WorkSchedule schedule;
        bool mealSubsidyEnabled = true;
        bool overtimeOffsetsMissingWork = false;
        int targetOvertimeMinutes = 150;
        bool requiresRepair = false;
        PersonalPlan plan;

        bool operator==(const GlobalSettings&) const = default;

        [[nodiscard]] MonthlyRules monthlyRules() const
        {
            return { .mealEnabled = mealSubsidyEnabled,
                     .offsetEnabled = overtimeOffsetsMissingWork,
                     .targetMinutesPerDay = targetOvertimeMinutes };
        }
    };

    [[nodiscard]] bool hasNewerStorageVersion(const QSettings& settings);
    [[nodiscard]] GlobalSettings loadGlobalSettings(const QSettings& settings);
    [[nodiscard]] bool canAutoRepairGlobalSettings(const QSettings& settings);
    [[nodiscard]] QMap<int, GlobalSettings> recoveryChoices(const QSettings& settings);
    [[nodiscard]] bool recoverSettings(QSettings& settings, int selected, const QString& safetyFile);
    [[nodiscard]] bool saveGlobalSettings(QSettings& settings, const GlobalSettings& globalSettings);
    [[nodiscard]] bool remindersEnabled(const QSettings& settings);
    [[nodiscard]] bool saveReminders(QSettings& settings, bool enabled);

    enum class RecordReadError
    {
        Missing,
        Corrupt,
        UnsupportedDate
    };
    using RecordReadResult = std::expected<AttendanceRecord, RecordReadError>;

    [[nodiscard]] RecordRange loadAll(const QSettings& settings, const WorkSchedule& fallback);
    [[nodiscard]] RecordRange loadRange(const QSettings& settings,
                                        QDate first,
                                        QDate last,
                                        const WorkSchedule& fallback,
                                        QDate exclude = { });
    [[nodiscard]] RecordRange
        loadMonth(const QSettings& settings, QDate month, const WorkSchedule& fallback, QDate exclude = { });

    [[nodiscard]] QList<ShiftOverlap> overlapsForChanges(const QSettings& settings,
                                                         const QMap<QDate, AttendanceRecord>& changes);
    using ConfirmOverlaps = std::function<bool(const QList<ShiftOverlap>&)>;
    [[nodiscard]] bool punchIn(QSettings& settings,
                               const QDateTime& now,
                               const WorkSchedule& schedule,
                               const ConfirmOverlaps& confirm = { },
                               const ShiftCycle& cycle = { });
    [[nodiscard]] bool resume(QSettings& settings, const QDateTime& now, const ConfirmOverlaps& confirm = { });
    [[nodiscard]] bool
        punchOut(QSettings& settings, QDate date, const QDateTime& now, const ConfirmOverlaps& confirm = { });
    [[nodiscard]] RecordReadResult
        loadRecord(const QSettings& settings, const QDate& date, const WorkSchedule& scheduleFallback);
    [[nodiscard]] bool saveRecord(QSettings& settings, const QDate& date, const AttendanceRecord& record);
    [[nodiscard]] bool removeRecord(QSettings& settings, const QDate& date);
    [[nodiscard]] bool migrateLegacyRecords(QSettings& settings, const WorkSchedule& currentSchedule);
} // namespace AttendanceSettings
