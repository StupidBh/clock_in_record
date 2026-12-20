#pragma once
#include "Application/Theme.h"
#include "Attendance/AttendanceStatistics.h"
#include <QFontMetrics>
#include <QSize>
#include <QTextCharFormat>

struct CalendarAttendanceData
{
    QString primary;
    QString secondary;
    QString compact;
    QString details;
    QString badge;
    bool nextDay = false;
    bool hours = false;
    AttendanceTheme::DayTone tone = AttendanceTheme::DayTone::Normal;
    bool attention = false;
    bool canDelete = true;
    bool hasNote = false;
    bool meal = false;

    bool operator==(const CalendarAttendanceData&) const = default;
};

namespace CalendarPresentation {
    inline constexpr int GridDays = 6 * 7;

    struct GridOptions
    {
        QDate first;
        MonthlyRules rules;
        bool hours = false;
    };

    struct Grid
    {
        QMap<QDate, CalendarAttendanceData> cells;
        QMap<QDate, QTextCharFormat> formats;
    };

    struct CellText
    {
        QString badge;
        QString body;
    };

    [[nodiscard]] CalendarAttendanceData describe(const AttendanceRecord& record, MonthlyRules rules, bool hours);
    [[nodiscard]] Grid buildGrid(const RecordRange& visible,
                                 const MonthlyReview& review,
                                 const ShiftCycle& cycle,
                                 const GridOptions& options,
                                 const QPalette& palette);
    [[nodiscard]] CellText layout(const CalendarAttendanceData& cell,
                                  int badgeWidth,
                                  QSize bodySize,
                                  const QFontMetrics& badgeFont,
                                  const QFontMetrics& bodyFont);
} // namespace CalendarPresentation
