#pragma once
#include "Application/Theme.h"
#include "Attendance/AttendanceStatistics.h"
#include <QFontMetrics>
#include <QSize>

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
    struct CellText
    {
        QString badge;
        QString body;
    };

    [[nodiscard]] CalendarAttendanceData describe(const AttendanceRecord& record, MonthlyRules rules, bool hours);
    [[nodiscard]] CellText layout(const CalendarAttendanceData& cell,
                                  int badgeWidth,
                                  QSize bodySize,
                                  const QFontMetrics& badgeFont,
                                  const QFontMetrics& bodyFont);
} // namespace CalendarPresentation
