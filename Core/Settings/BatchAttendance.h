#pragma once
#include "Attendance/AttendanceTypes.h"

#include <QList>
#include <QMap>
#include <QSet>
#include <QString>

#include <expected>
#include <optional>

class QSettings;

class BatchAttendance {
public:
    enum class Mode
    {
        Fill,
        Modify,
        Mark
    };

    struct Options
    {
        QDate first;
        QDate last;
        Mode mode = Mode::Fill;
        bool weekdaysOnly = true;
        bool includeTodayAndFuture = false;
        DayType marker = DayType::Workday;
        QTime arrival;
        QTime departure;
        bool nextDay = false;
        ShiftCycle cycle;
    };

    struct Change
    {
        std::optional<AttendanceRecord> before;
        AttendanceRecord after;
    };

    using Plan = QMap<QDate, Change>;

    struct Result
    {
        int written = 0;
        QDate failed;
        QList<QDate> conflicts;
    };

    [[nodiscard]] static std::expected<Plan, QString> plan(const Options& options,
                                                           QDate today,
                                                           const WorkSchedule& schedule,
                                                           const QMap<QDate, AttendanceRecord>& records,
                                                           const QSet<QDate>& corruptDates);
    using Calendar = QMap<QDate, DayType>;
    [[nodiscard]] static std::expected<Calendar, QString> parseCalendar(const QByteArray& json);
    [[nodiscard]] static Plan calendarPlan(const Calendar& calendar,
                                           const QSettings& store,
                                           const WorkSchedule& schedule,
                                           bool replaceMarkers);

    static constexpr int MaxCsvBytes = 64 * 1024;

    struct CsvPreview
    {
        Plan changes;
        QStringList skipped;
    };

    [[nodiscard]] static std::expected<CsvPreview, QString> previewCsv(const QByteArray& csv,
                                                                       const QSettings& store,
                                                                       QDateTime now,
                                                                       const WorkSchedule& schedule,
                                                                       const ShiftCycle& cycle);

    [[nodiscard]] Result apply(QSettings& store, const Plan& plan);
    [[nodiscard]] Result undo(QSettings& store);

    [[nodiscard]] const Plan& latest() const { return m_latest; }

    void clear() { m_latest.clear(); }

private:
    Plan m_latest;
};
