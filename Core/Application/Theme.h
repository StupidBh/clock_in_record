#pragma once
#include <QColor>
#include <Qt>

class QApplication;
class QPalette;

namespace AttendanceTheme {
    enum class DayTone
    {
        Normal,
        Extra,
        Short,
        Pending,
        Marker
    };
    void apply(QApplication& application, Qt::ColorScheme colorScheme);

    [[nodiscard]] QColor attendanceBackground(const QPalette& palette, DayTone tone);
    [[nodiscard]] QColor attendanceForeground(const QPalette& palette);
    [[nodiscard]] QColor weekendForeground(const QPalette& palette);
} // namespace AttendanceTheme
