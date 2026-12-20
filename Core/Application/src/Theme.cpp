#include "Application/Theme.h"

#include <QApplication>
#include <QAbstractButton>
#include <QFile>
#include <QPalette>
#include <QStyle>
#include <QWidget>

#include <array>
#include <utility>

using namespace Qt::StringLiterals;

namespace {
    struct ThemeColors
    {
        QColor window;
        QColor surface;
        QColor raisedSurface;
        QColor border;
        QColor text;
        QColor mutedText;
        QColor accent;
        QColor accentHover;
        QColor accentPressed;
        QColor accentText;
        QColor error;
        QColor success;
        QColor warning;
        QColor link;
    };

    [[nodiscard]] bool isDarkTheme(const QApplication& application, const Qt::ColorScheme colorScheme)
    {
        if (colorScheme == Qt::ColorScheme::Dark) {
            return true;
        }
        if (colorScheme == Qt::ColorScheme::Light) {
            return false;
        }

        return application.palette().color(QPalette::Window).lightness() < 128;
    }

    [[nodiscard]] ThemeColors colorsFor(const bool dark)
    {
        if (dark) {
            return {
                QColor(u"#121823"_s), QColor(u"#1c2534"_s), QColor(u"#293548"_s), QColor(u"#364458"_s),
                QColor(u"#f0f4fc"_s), QColor(u"#b0bfd3"_s), QColor(u"#3162ce"_s), QColor(u"#3969d8"_s),
                QColor(u"#254fae"_s), QColor(u"#ffffff"_s), QColor(u"#ff9a9e"_s), QColor(u"#72dfb7"_s),
                QColor(u"#ffc27d"_s), QColor(u"#99c1ff"_s),
            };
        }

        return {
            QColor(u"#f3f6fb"_s), QColor(u"#ffffff"_s), QColor(u"#edf2fa"_s), QColor(u"#dce3ef"_s),
            QColor(u"#19273e"_s), QColor(u"#54657d"_s), QColor(u"#285bd5"_s), QColor(u"#214fbd"_s),
            QColor(u"#183e9e"_s), QColor(u"#ffffff"_s), QColor(u"#b4293f"_s), QColor(u"#087252"_s),
            QColor(u"#96520b"_s), QColor(u"#2355c5"_s),
        };
    }

    [[nodiscard]] QPalette createPalette(const ThemeColors& colors)
    {
        QPalette palette;
        palette.setColor(QPalette::Window, colors.window);
        palette.setColor(QPalette::WindowText, colors.text);
        palette.setColor(QPalette::Base, colors.surface);
        palette.setColor(QPalette::AlternateBase, colors.raisedSurface);
        palette.setColor(QPalette::ToolTipBase, colors.raisedSurface);
        palette.setColor(QPalette::ToolTipText, colors.text);
        palette.setColor(QPalette::Text, colors.text);
        palette.setColor(QPalette::Button, colors.raisedSurface);
        palette.setColor(QPalette::ButtonText, colors.text);
        palette.setColor(QPalette::BrightText, colors.accentText);
        palette.setColor(QPalette::Light, colors.raisedSurface.lighter(115));
        palette.setColor(QPalette::Midlight, colors.raisedSurface);
        palette.setColor(QPalette::Mid, colors.border);
        palette.setColor(QPalette::Dark, colors.border.darker(125));
        palette.setColor(QPalette::Shadow, colors.window.darker(150));
        palette.setColor(QPalette::Highlight, colors.accent);
        palette.setColor(QPalette::HighlightedText, colors.accentText);
        palette.setColor(QPalette::Link, colors.link);
        palette.setColor(QPalette::LinkVisited, colors.link);
        palette.setColor(QPalette::PlaceholderText, colors.mutedText);
        palette.setColor(QPalette::Accent, colors.accent);

        palette.setColor(QPalette::Disabled, QPalette::WindowText, colors.mutedText);
        palette.setColor(QPalette::Disabled, QPalette::Text, colors.mutedText);
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, colors.mutedText);
        palette.setColor(QPalette::Disabled, QPalette::Base, colors.raisedSurface);
        return palette;
    }

    [[nodiscard]] QString createStyleSheet(const ThemeColors& colors)
    {
        QString styleSheet = QStringLiteral(R"(
QMainWindow, QDialog {
    background-color: @WINDOW@;
    color: @TEXT@;
}
QLabel {
    color: @TEXT@;
    background-color: transparent;
}
QLabel#pageTitleLabel {
    font-size: @TITLE_FONT@;
    font-weight: 600;
    padding: 0;
}
QLabel#sectionTitleLabel, QLabel#todayDate, QLabel#dialogDateLabel, QLabel#calculationResultLabel {
    font-size: @SECTION_FONT@;
    font-weight: 600;
}
QLabel#todayStatus, QLabel#targetPercent, QLabel#departureCountdown {
    font-weight: 600;
}
QLabel#targetPercent {
    color: @LINK@;
}
QLabel#todayShiftDetails {
    font-size: 14px;
}
QLabel#departureCountdown {
    background-color: @SURFACE@;
    border: 1px solid @BORDER@;
    border-radius: 6px;
    padding: 0 6px;
}
QLabel#statsOvertimeValueLabel {
    font-size: 17px;
    font-weight: 600;
}
QLabel#calendarHint,
QLabel#statisticsPeriodLabel,
QLabel#calculationResultDetailLabel,
QLabel#settingsStatusLabel,
QLabel[role="hint"],
QLabel[statisticsRole="metric"],
QLabel[resultRole="metric"] {
    color: @MUTED_TEXT@;
}
QLabel[statisticsRole="value"],
QLabel[resultRole="value"] {
    font-weight: 600;
}
QLabel[tone="error"] {
    color: @ERROR@;
}
QLabel[tone="warning"] {
    color: @WARNING@;
}
QLabel[tone="positive"] {
    color: @SUCCESS@;
}
QLabel#forecast {
    color: @MUTED_TEXT@;
    border-top: 1px solid @BORDER@;
    padding-top: @GAP@;
}
QCheckBox {
    spacing: 6px;
}
QCheckBox::indicator {
    width: 14px;
    height: 14px;
    background: @SURFACE@;
    border: 1px solid @MUTED_TEXT@;
    border-radius: 3px;
}
QCheckBox::indicator:checked {
    background: @ACCENT@;
    border-color: @ACCENT@;
    image: url(:/Icons/check.svg);
}
QCheckBox::indicator:disabled {
    border-color: @BORDER@;
}
QCheckBox::indicator:checked:disabled {
    background: @MUTED_TEXT@;
}
QCheckBox:focus, QCheckBox:hover:enabled {
    color: @LINK@;
}
QLabel#settingsErrorLabel {
    color: @ERROR@;
    padding: 3px 0;
}
QGroupBox {
    color: @TEXT@;
    background-color: transparent;
    border: 1px solid @BORDER@;
    border-radius: 4px;
    margin-top: 8px;
    padding-top: 8px;
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 8px;
    padding: 0 4px;
    color: @TEXT@;
    background-color: @WINDOW@;
}
QWidget#todayPanel, QWidget#calendarPanel, QWidget#inspectorPanel,
QWidget#settingsSection, QWidget#calculationResultPanel {
    background-color: @SURFACE@;
    border: 1px solid @BORDER@;
    border-radius: @PANEL_RADIUS@;
}
QScrollArea#inspectorScrollArea, QWidget#statisticsGrid {
    background-color: @SURFACE@;
    border: none;
}
QWidget#reportDivider {
    background-color: @BORDER@;
}
QLabel#annualSummary {
    background: @SURFACE@;
    border: 1px solid @BORDER@;
    border-radius: @PANEL_RADIUS@;
    padding: 12px;
    font-weight: 600;
}
QTableWidget#annualTable {
    background: @SURFACE@;
    alternate-background-color: @WINDOW@;
    border: 1px solid @BORDER@;
    selection-background-color: @ACCENT@;
    selection-color: @ACCENT_TEXT@;
}
QTableWidget#annualTable::item {
    padding: 0 6px;
}
QTableWidget#annualTable QHeaderView::section {
    background: @RAISED_SURFACE@;
    color: @TEXT@;
    border: none;
    padding: @GAP@;
    font-weight: 600;
}
QProgressBar#targetProgress, QProgressBar#workTrend, QProgressBar#overtimeTrend {
    background-color: @RAISED_SURFACE@;
    border: none;
    border-radius: 4px;
}
QProgressBar#overtimeTrend::chunk {
    background-color: @SUCCESS@;
    border-radius: 4px;
}
QProgressBar#targetProgress::chunk, QProgressBar#workTrend::chunk {
    background-color: @ACCENT@;
    border-radius: 4px;
}
QScrollArea#globalSettingsScrollArea,
QScrollArea#globalSettingsScrollArea > QWidget > QWidget {
    background-color: transparent;
}
QPushButton {
    color: @TEXT@;
    background-color: @SURFACE@;
    border: 1px solid @BORDER@;
    border-radius: @CONTROL_RADIUS@;
    min-height: @BUTTON_CONTENT@;
    padding: 5px 11px;
}
QPushButton:hover {
    background-color: @RAISED_SURFACE@;
    border-color: @ACCENT_HOVER@;
}
QPushButton:pressed {
    background-color: @BORDER@;
}
QPushButton#todayButton {
    padding: 3px 10px;
}
QPushButton[role="segment"] {
    background-color: @SURFACE@;
    border-radius: 0;
    padding: 3px 9px;
}
QPushButton#punchView { border-top-left-radius: 4px; border-bottom-left-radius: 4px; }
QPushButton#hoursView { border-top-right-radius: 4px; border-bottom-right-radius: 4px; }
QPushButton[role="segment"]:checked {
    color: @ACCENT_TEXT@;
    background-color: @ACCENT@;
    border-color: @ACCENT@;
}
QPushButton[role="segment"]:focus, QPushButton[role="ghost"]:focus {
    border-color: @LINK@;
}
QPushButton[role="ghost"] {
    color: @LINK@;
    background-color: transparent;
    border-color: transparent;
    padding: 4px 7px;
}
QPushButton[role="ghost"]:hover {
    background-color: @RAISED_SURFACE@;
}
QPushButton[role="primary"]:enabled {
    color: @ACCENT_TEXT@;
    background-color: @ACCENT@;
    border-color: @ACCENT@;
}
QPushButton[role="primary"]:enabled:hover {
    background-color: @ACCENT_HOVER@;
    border-color: @ACCENT_HOVER@;
}
QPushButton[role="primary"]:enabled:pressed {
    background-color: @ACCENT_PRESSED@;
    border-color: @ACCENT_PRESSED@;
}
QPushButton[role="danger"] {
    color: @ERROR@;
    background-color: transparent;
}
QPushButton[role="danger"]:hover {
    border-color: @ERROR@;
}
QToolButton#collapsibleToggleButton {
    color: @TEXT@;
    background-color: transparent;
    border: none;
    font-weight: 600;
    padding: 6px 4px;
    text-align: left;
}
QToolButton#collapsibleToggleButton:hover,
QToolButton#collapsibleToggleButton:checked {
    background-color: @RAISED_SURFACE@;
}
QPushButton:disabled, QTimeEdit:disabled, QComboBox:disabled {
    color: @MUTED_TEXT@;
    border-color: @BORDER@;
    background-color: @WINDOW@;
}
QTimeEdit, QDoubleSpinBox, QComboBox, QSpinBox#annualYear {
    color: @TEXT@;
    background-color: @SURFACE@;
    border: 1px solid @BORDER@;
    border-radius: @CONTROL_RADIUS@;
    min-height: @FIELD_CONTENT@;
    padding: 3px 6px;
    selection-background-color: @ACCENT@;
    selection-color: @ACCENT_TEXT@;
}
QComboBox::drop-down {
    border: none;
    width: 24px;
}
QComboBox::down-arrow {
    image: url(@SPIN_DOWN_ARROW@);
    width: 9px;
    height: 5px;
}
QTimeEdit:focus, QDoubleSpinBox:focus, QComboBox:focus, QSpinBox#annualYear:focus,
QPushButton:focus, QToolButton:focus {
    border-color: @LINK@;
}
QPushButton[role="primary"]:enabled:focus {
    border-color: @ACCENT_TEXT@;
}
QToolButton#collapsibleToggleButton:focus, QCalendarWidget QToolButton:focus {
    border: 1px solid @LINK@;
}
QTimeEdit[validationError="true"] {
    border-color: @ERROR@;
}
QTimeEdit::up-button, QDoubleSpinBox::up-button, QSpinBox#annualYear::up-button {
    subcontrol-origin: border;
    subcontrol-position: top right;
    width: 18px;
    background-color: @RAISED_SURFACE@;
    border-left: 1px solid @BORDER@;
    border-bottom: 1px solid @BORDER@;
    border-top-right-radius: 3px;
}
QTimeEdit::down-button, QDoubleSpinBox::down-button, QSpinBox#annualYear::down-button {
    subcontrol-origin: border;
    subcontrol-position: bottom right;
    width: 18px;
    background-color: @RAISED_SURFACE@;
    border-left: 1px solid @BORDER@;
    border-bottom-right-radius: 3px;
}
QTimeEdit::up-button:hover, QTimeEdit::down-button:hover,
QDoubleSpinBox::up-button:hover, QDoubleSpinBox::down-button:hover,
QSpinBox#annualYear::up-button:hover, QSpinBox#annualYear::down-button:hover {
    background-color: @BORDER@;
}
QTimeEdit::up-button:pressed, QTimeEdit::down-button:pressed,
QDoubleSpinBox::up-button:pressed, QDoubleSpinBox::down-button:pressed,
QSpinBox#annualYear::up-button:pressed, QSpinBox#annualYear::down-button:pressed {
    background-color: @SURFACE@;
}
QTimeEdit::up-arrow, QDoubleSpinBox::up-arrow, QSpinBox#annualYear::up-arrow {
    image: url(@SPIN_UP_ARROW@);
    width: 8px;
    height: 5px;
}
QTimeEdit::down-arrow, QDoubleSpinBox::down-arrow, QSpinBox#annualYear::down-arrow {
    image: url(@SPIN_DOWN_ARROW@);
    width: 8px;
    height: 5px;
}
QMenu {
    color: @TEXT@;
    background-color: @SURFACE@;
    border: 1px solid @BORDER@;
}
QMenu::item:selected {
    color: @ACCENT_TEXT@;
    background-color: @ACCENT@;
}
QToolTip {
    color: @TEXT@;
    background-color: @RAISED_SURFACE@;
    border: 1px solid @BORDER@;
}
QCalendarWidget {
    color: @TEXT@;
    background-color: transparent;
    border: none;
}
QWidget#calendarNavigation {
    background-color: transparent;
    border-bottom: 1px solid @BORDER@;
}
#calendarNavigation QSpinBox, #calendarNavigation QToolButton {
    color: @TEXT@;
    background-color: transparent;
    border: 1px solid transparent;
    border-radius: 5px;
    font-size: 14px;
    font-weight: 600;
    padding: 4px;
}
#calendarNavigation QToolButton::menu-indicator {
    subcontrol-position: right center;
}
#calendarNavigation QSpinBox:focus, #calendarNavigation QToolButton:focus {
    border-color: @LINK@;
}
#calendarNavigation QToolButton:hover {
    background-color: @RAISED_SURFACE@;
}
#calendarNavigation QToolButton:pressed {
    background-color: @BORDER@;
}
#calendarNavigation QToolButton[calendarMonthArrow="true"] {
    min-width: 24px;
    padding: 4px 2px;
}
QCalendarWidget QTableView {
    background-color: @SURFACE@;
    alternate-background-color: @SURFACE@;
    gridline-color: @BORDER@;
    selection-background-color: @ACCENT@;
    selection-color: @ACCENT_TEXT@;
    outline: none;
}
QCalendarWidget QHeaderView::section {
    color: @TEXT@;
    background-color: @RAISED_SURFACE@;
    border: none;
    border-right: 1px solid @BORDER@;
    border-bottom: 1px solid @BORDER@;
    padding: 8px 4px;
}
QSplitter::handle {
    background-color: @WINDOW@;
}
)");

        using namespace AttendanceTheme;
        const std::array dimensions {
            std::pair { u"@GAP@"_s, Gap },
            std::pair { u"@TITLE_FONT@"_s, TitleFontSize },
            std::pair { u"@SECTION_FONT@"_s, SectionFontSize },
            std::pair { u"@PANEL_RADIUS@"_s, PanelRadius },
            std::pair { u"@CONTROL_RADIUS@"_s, ControlRadius },
            // Qt measures min-height inside the padding and the one-pixel border.
            std::pair { u"@BUTTON_CONTENT@"_s, ControlHeight - 2 * (5 + 1) },
            std::pair { u"@FIELD_CONTENT@"_s, ControlHeight - 2 * (3 + 1) },
        };
        for (const auto& [token, pixels] : dimensions) {
            styleSheet.replace(token, QString::number(pixels) + u"px");
        }
        const std::array replacements {
            std::pair { u"@WINDOW@"_s, colors.window },
            std::pair { u"@SURFACE@"_s, colors.surface },
            std::pair { u"@RAISED_SURFACE@"_s, colors.raisedSurface },
            std::pair { u"@BORDER@"_s, colors.border },
            std::pair { u"@TEXT@"_s, colors.text },
            std::pair { u"@MUTED_TEXT@"_s, colors.mutedText },
            std::pair { u"@ACCENT@"_s, colors.accent },
            std::pair { u"@LINK@"_s, colors.link },
            std::pair { u"@ACCENT_HOVER@"_s, colors.accentHover },
            std::pair { u"@ACCENT_PRESSED@"_s, colors.accentPressed },
            std::pair { u"@ACCENT_TEXT@"_s, colors.accentText },
            std::pair { u"@ERROR@"_s, colors.error },
            std::pair { u"@SUCCESS@"_s, colors.success },
            std::pair { u"@WARNING@"_s, colors.warning },
        };
        for (const auto& [token, color] : replacements) {
            styleSheet.replace(token, color.name());
        }
        const bool dark = colors.window.lightness() < 128;
        const auto palette = createPalette(colors);
        using AttendanceTheme::DayTone;
        for (const auto tone : { DayTone::Normal, DayTone::Extra, DayTone::Short, DayTone::Pending, DayTone::Marker }) {
            styleSheet +=
                u"QLabel[dayTone=\"%1\"] { background-color:%2; color:%3; padding:2px 8px; border-radius:5px; }"_s
                    .arg(static_cast<int>(tone))
                    .arg(AttendanceTheme::attendanceBackground(palette, tone).name(),
                         AttendanceTheme::attendanceForeground(palette, tone).name());
        }
        styleSheet.replace(u"@SPIN_UP_ARROW@"_s,
                           dark ? u":/Icons/spin-arrow-up-dark.svg"_s : u":/Icons/spin-arrow-up-light.svg"_s);
        styleSheet.replace(u"@SPIN_DOWN_ARROW@"_s,
                           dark ? u":/Icons/spin-arrow-down-dark.svg"_s : u":/Icons/spin-arrow-down-light.svg"_s);
        return styleSheet;
    }
} // namespace

void AttendanceTheme::setButtonIcon(QAbstractButton& button, const QStringView name)
{
    button.setProperty("lucideIcon", name.toString());
    QFile svg(u":/Icons/lucide/%1.svg"_s.arg(name));
    if (!svg.open(QIODevice::ReadOnly)) {
        return;
    }
    const auto role = button.property("role").toString();
    const auto colors = QApplication::palette();
    const QColor stroke = role == u"danger" ? colorsFor(colors.color(QPalette::Window).lightness() < 128).error
                                            : colors.color(role == u"primary" ? QPalette::HighlightedText
                                                           : role == u"ghost" ? QPalette::Link
                                                                              : QPalette::ButtonText);
    QPixmap icon;
    icon.loadFromData(svg.readAll().replace("currentColor", stroke.name().toLatin1()), "SVG");
    button.setIcon(QIcon(icon));
    button.setIconSize(QSize(16, 16));
}

void AttendanceTheme::apply(QApplication& application, const Qt::ColorScheme colorScheme)
{
    const ThemeColors colors = colorsFor(isDarkTheme(application, colorScheme));
    application.setPalette(createPalette(colors));
    application.setStyleSheet(createStyleSheet(colors));
    for (auto* widget : QApplication::allWidgets()) {
        if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
            const auto name = button->property("lucideIcon").toString();
            if (!name.isEmpty()) {
                setButtonIcon(*button, name);
            }
        }
    }
}

void AttendanceTheme::setStyleProperty(QWidget& widget, const char* name, const QVariant& value)
{
    if (widget.property(name) == value) {
        return;
    }
    widget.setProperty(name, value);
    widget.style()->unpolish(&widget);
    widget.style()->polish(&widget);
    widget.update();
}

void AttendanceTheme::setTone(QWidget& widget, const QStringView tone)
{
    setStyleProperty(widget, "tone", tone.toString());
}

QColor AttendanceTheme::attendanceBackground(const QPalette& palette, const DayTone tone)
{
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    switch (tone) {
    case DayTone::Pending: return QColor(dark ? u"#502837"_s : u"#ffe8eb"_s);
    case DayTone::Short  : return QColor(dark ? u"#493423"_s : u"#fff1db"_s);
    case DayTone::Extra  : return QColor(dark ? u"#203a5c"_s : u"#e5f0ff"_s);
    case DayTone::Marker : return palette.color(QPalette::AlternateBase);
    default              : return QColor(dark ? u"#184338"_s : u"#def7ed"_s);
    }
}

QColor AttendanceTheme::attendanceForeground(const QPalette& palette, const DayTone tone)
{
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    switch (tone) {
    case DayTone::Pending: return QColor(dark ? u"#ffa6b3"_s : u"#a52240"_s);
    case DayTone::Short  : return QColor(dark ? u"#ffca87"_s : u"#8d4a08"_s);
    case DayTone::Extra  : return QColor(dark ? u"#b2d6ff"_s : u"#174fa7"_s);
    case DayTone::Marker : return palette.color(QPalette::PlaceholderText);
    default              : return QColor(dark ? u"#91e8c9"_s : u"#066348"_s);
    }
}

QColor AttendanceTheme::weekendForeground(const QPalette& palette)
{
    return palette.color(QPalette::Window).lightness() < 128 ? QColor(u"#ff968f"_s) : QColor(u"#9c3038"_s);
}
