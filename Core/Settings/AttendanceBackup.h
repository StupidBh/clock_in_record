#pragma once
#include "Settings/AttendanceSettings.h"

namespace AttendanceBackup {
    struct Snapshot
    {
        AttendanceSettings::GlobalSettings settings;
        bool reminders = false;
        QMap<QDate, AttendanceRecord> records;
        bool operator==(const Snapshot&) const = default;
    };

    using ReadResult = std::expected<Snapshot, QString>;
    using Status = std::expected<void, QString>;
    [[nodiscard]] ReadResult capture(QSettings& store);
    [[nodiscard]] ReadResult read(const QString& path);
    [[nodiscard]] Status write(const QString& path, const Snapshot& data);

    enum class Mode
    {
        Missing,
        Range,
        Selected,
        Full
    };

    struct Selection
    {
        Mode mode = Mode::Missing;
        QDate first;
        QDate last;
        QSet<QDate> overwrite;
    };

    struct Preview
    {
        Snapshot result;
        int added = 0;
        int replaced = 0;
        int removed = 0;
        QList<ShiftOverlap> overlaps;
    };

    [[nodiscard]] Preview preview(const Snapshot& local, const Snapshot& incoming, const Selection& selection);
    [[nodiscard]] Status
        restore(QSettings& store, const Snapshot& local, const Snapshot& target, const QString& safetyPath);
} // namespace AttendanceBackup
