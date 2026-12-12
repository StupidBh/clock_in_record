#pragma once
#include <QColor>
#include <QStringView>
#include <Qt>

class QApplication;
class QPalette;
class QVariant;
class QWidget;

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
    void setStyleProperty(QWidget& widget, const char* name, const QVariant& value);
    void setTone(QWidget& widget, QStringView tone);

    [[nodiscard]] QColor attendanceBackground(const QPalette& palette, DayTone tone);
    [[nodiscard]] QColor attendanceForeground(const QPalette& palette);
    [[nodiscard]] QColor weekendForeground(const QPalette& palette);
} // namespace AttendanceTheme
