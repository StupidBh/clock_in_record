#pragma once
#include <QColor>
#include <QStringView>
#include <Qt>

class QApplication;
class QAbstractButton;
class QPalette;
class QVariant;
class QWidget;

namespace AttendanceTheme {
    constexpr int SmallGap = 4;
    constexpr int Gap = 8;
    constexpr int SectionGap = 12;
    constexpr int Margin = 16;
    constexpr int ControlRadius = 6;
    constexpr int PanelRadius = 10;
    constexpr int ControlHeight = 34;
    constexpr int SectionFontSize = 15;
    constexpr int TitleFontSize = 20;

    void setButtonIcon(QAbstractButton& button, QStringView name);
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
    [[nodiscard]] QColor attendanceForeground(const QPalette& palette, DayTone tone);
    [[nodiscard]] QColor weekendForeground(const QPalette& palette);
} // namespace AttendanceTheme
