#include "Calendar/CustomCalendarWidget.h"
#include "Application/Theme.h"

#include <QApplication>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainterStateGuard>
#include <QPushButton>
#include <QTableView>
#include <QTextCharFormat>
#include <QToolButton>
#include <QToolTip>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

CustomCalendarWidget::CustomCalendarWidget(QWidget* parent) :
    QCalendarWidget(parent)
{
    setDateRange(QDate(1, 1, 1), QDate(9999, 12, 31));
    setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);

    m_tableView = findChild<QTableView*>();
    if (m_tableView && m_tableView->viewport()) {
        m_tableView->viewport()->installEventFilter(this);
        m_tableView->setMouseTracking(true);
        m_tableView->installEventFilter(this);
        auto* rows = m_tableView->verticalHeader();
        rows->setSectionResizeMode(0, QHeaderView::Fixed);
        rows->resizeSection(0, qMax(28, fontMetrics().height() + 8));
    }

    // Qt exposes these navigation controls only through its internal object names.
    const auto configureMonthButton = [this](const QString& name, const QString& text) {
        if (auto* const button = findChild<QToolButton*>(name)) {
            button->setProperty("calendarMonthArrow", true);
            button->setAccessibleName(text == u"‹" ? u"上个月"_s : u"下个月"_s);
            button->setToolTip(button->accessibleName());
            AttendanceTheme::setButtonIcon(*button, text == u"‹" ? u"chevron-left"_s : u"chevron-right"_s);
            button->setArrowType(Qt::NoArrow);
            button->setText(text);
            button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        }
    };
    configureMonthButton(u"qt_calendar_prevmonth"_s, u"‹"_s);
    configureMonthButton(u"qt_calendar_nextmonth"_s, u"›"_s);
    if (auto* const navigation = findChild<QWidget*>(u"qt_calendar_navigationbar"_s)) {
        navigation->setProperty("calendarNavigationBar", true);
        if (auto* const layout = qobject_cast<QHBoxLayout*>(navigation->layout())) {
            auto* const today = new QPushButton(u"今天"_s, navigation);
            today->setObjectName(u"todayButton"_s);
            today->setToolTip(u"返回并选中今天"_s);
            layout->setContentsMargins(8, 6, 8, 6);
            auto* const year = navigation->findChild<QToolButton*>(u"qt_calendar_yearbutton"_s);
            auto* const month = navigation->findChild<QToolButton*>(u"qt_calendar_monthbutton"_s);
            auto* const next = navigation->findChild<QToolButton*>(u"qt_calendar_nextmonth"_s);
            if (year && month && next) {
                layout->insertWidget(1, year);
                layout->insertWidget(2, month);
                layout->insertWidget(3, next);
            }
            layout->insertWidget(layout->indexOf(next) + 1, today);
            connect(today, &QPushButton::clicked, this, [this]() {
                setSelectionMode(QCalendarWidget::SingleSelection);
                setSelectedDate(QDate::currentDate());
            });
        }
    }
    updateThemeFormats();

    connect(this, &QCalendarWidget::currentPageChanged, this, [this]() {
        m_dateRects.clear();
        m_hoveredDate = { };
    });
}

void CustomCalendarWidget::replaceAttendanceData(QMap<QDate, CalendarAttendanceData> attendanceData,
                                                 const QMap<QDate, QTextCharFormat>& dateFormats)
{
    if (m_attendanceData == attendanceData && dateTextFormat() == dateFormats) {
        return;
    }

    const bool updatesWereEnabled = updatesEnabled();
    if (updatesWereEnabled) {
        setUpdatesEnabled(false);
    }

    setDateTextFormat(QDate(), QTextCharFormat());
    for (auto it = dateFormats.constBegin(); it != dateFormats.constEnd(); ++it) {
        setDateTextFormat(it.key(), it.value());
    }
    m_attendanceData = std::move(attendanceData);

    if (updatesWereEnabled) {
        setUpdatesEnabled(true);
    }
}

void CustomCalendarWidget::clearDateSelection()
{
    const QDate previouslySelectedDate = selectedDate();
    setSelectionMode(QCalendarWidget::NoSelection);
    updateCell(previouslySelectedDate);
}

void CustomCalendarWidget::paintCell(QPainter* painter, const QRect& rect, const QDate date) const
{
    m_dateRects[date] = rect;

    if (date < minimumDate() || date > maximumDate()) {
        QCalendarWidget::paintCell(painter, rect, date);
        return;
    }

    QPainterStateGuard guard(painter);
    painter->setClipRect(rect);
    painter->setRenderHint(QPainter::Antialiasing);
    // The calendar itself is transparent so the surrounding panel can paint its rounded corners.
    const auto colors = QApplication::palette();
    const bool thisMonth = date.month() == monthShown() && date.year() == yearShown();
    const bool today = date == QDate::currentDate();
    const auto it = m_attendanceData.constFind(date);
    const auto format = dateTextFormat(date);
    QColor background = colors.color(thisMonth ? QPalette::Base : QPalette::Window);
    QColor foreground = colors.color(thisMonth ? QPalette::Text : QPalette::PlaceholderText);
    if (thisMonth && date.dayOfWeek() >= Qt::Saturday) {
        foreground = AttendanceTheme::weekendForeground(colors);
    }
    if (format.background().style() != Qt::NoBrush) {
        background = format.background().color();
    }
    if (format.foreground().style() != Qt::NoBrush) {
        foreground = format.foreground().color();
    }
    painter->fillRect(rect, background);
    const QRect cellRect = rect.adjusted(1, 1, -1, -1);
    const bool selected = selectionMode() != QCalendarWidget::NoSelection && date == selectedDate();
    if (selected || date == m_hoveredDate) {
        painter->setPen(QPen(colors.color(QPalette::Link), selected ? 2 : 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(cellRect);
    }

    QFont dayFont = painter->font();
    dayFont.setWeight(thisMonth || today ? QFont::DemiBold : QFont::Normal);
    painter->setFont(dayFont);
    const QFontMetrics dayMetrics(dayFont);
    const int dayLineHeight = dayMetrics.height();
    const int inset = rect.height() >= 3 * dayLineHeight + 6 ? 4 : 1;
    const QRect dayRect = cellRect.adjusted(3, inset, -4, 0);
    const QRect numberRect(dayRect.topLeft(), QSize(dayMetrics.horizontalAdvance(u"00"_s) + 6, dayLineHeight));
    if (today) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(colors.color(QPalette::Highlight));
        painter->drawRoundedRect(numberRect, 5, 5);
    }
    painter->setPen(today ? colors.color(QPalette::HighlightedText) : foreground);
    painter->drawText(numberRect, Qt::AlignCenter, QString::number(date.day()));
    if (it == m_attendanceData.constEnd()) {
        return;
    }
    painter->setPen(foreground);
    const auto& cell = it.value();
    if (!cell.badge.isEmpty() || cell.excludedFromTarget) {
        QFont statusFont = dayFont;
        statusFont.setWeight(QFont::Normal);
        if (statusFont.pointSizeF() > 0.0) {
            statusFont.setPointSizeF(std::max(7.0, statusFont.pointSizeF() * 0.78));
        }
        painter->setFont(statusFont);
        const QFontMetrics statusMetrics(statusFont);
        const int availableWidth = dayRect.width() - numberRect.width() - 2;
        QString badge = cell.badge.isEmpty() ? u"不计"_s : cell.badge;
        if (badge.startsWith(u"次日") && statusMetrics.horizontalAdvance(badge) > availableWidth) {
            badge = u"次日"_s;
        }
        const QRect badgeRect(dayRect.topLeft(), QSize(dayRect.width(), dayLineHeight));
        painter->drawText(badgeRect,
                          Qt::AlignRight | Qt::AlignVCenter,
                          statusMetrics.elidedText(badge, Qt::ElideRight, availableWidth));
    }

    QFont timeFont = dayFont;
    timeFont.setWeight(QFont::Normal);
    if (timeFont.pointSizeF() > 0.0) {
        timeFont.setPointSizeF(std::max(8.0, timeFont.pointSizeF() * 0.9));
    }
    else if (timeFont.pixelSize() > 0) {
        timeFont.setPixelSize(std::max(11, timeFont.pixelSize() - 1));
    }
    painter->setFont(timeFont);
    const QRect timeRect = cellRect.adjusted(2, dayLineHeight + inset, -2, -1);
    const QFontMetrics metrics(timeFont);
    const int lineHeight = qMax(metrics.height(), metrics.lineSpacing());
    if (timeRect.height() < lineHeight) {
        return;
    }
    const QString timeRange =
        cell.departureTime.isEmpty() ? cell.arrivalTime : u"%1 – %2"_s.arg(cell.arrivalTime, cell.departureTime);
    if (metrics.horizontalAdvance(timeRange) <= timeRect.width()) {
        painter->drawText(timeRect, Qt::AlignCenter, timeRange);
    }
    else if (timeRect.height() >= 2 * lineHeight && !cell.departureTime.isEmpty() &&
             metrics.horizontalAdvance(cell.arrivalTime) <= timeRect.width() &&
             metrics.horizontalAdvance(cell.departureTime) <= timeRect.width()) {
        painter->drawText(timeRect, Qt::AlignCenter, cell.arrivalTime + u"\n" + cell.departureTime);
    }
    else {
        const auto range = cell.arrivalTime + u"–" + cell.departureTime;
        const bool fits = !cell.departureTime.isEmpty() && metrics.horizontalAdvance(range) <= timeRect.width();
        painter->drawText(timeRect,
                          Qt::AlignCenter,
                          fits ? range : metrics.elidedText(cell.compactText, Qt::ElideRight, timeRect.width()));
    }
}

bool CustomCalendarWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_tableView && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (selectionMode() == QCalendarWidget::NoSelection) {
            setSelectionMode(QCalendarWidget::SingleSelection);
        }
        // Mouse clicks open the editor separately. Only intercept keyboard activation.
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            if (!key->isAutoRepeat()) {
                emit editRequested(selectedDate());
            }
            return true;
        }
    }
    if (m_tableView && watched == m_tableView->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (mouseEvent->button() == Qt::LeftButton && selectionMode() == QCalendarWidget::NoSelection) {
                setSelectionMode(QCalendarWidget::SingleSelection);
            }
        }
        else if (event->type() == QEvent::MouseMove || event->type() == QEvent::Leave) {
            const auto date =
                event->type() == QEvent::Leave ? QDate() : dateFromPosition(static_cast<QMouseEvent*>(event)->pos());
            if (date != m_hoveredDate) {
                const auto previous = std::exchange(m_hoveredDate, date);
                if (previous.isValid()) {
                    updateCell(previous);
                }
                if (date.isValid()) {
                    updateCell(date);
                }
            }
        }
        else if (event->type() == QEvent::ToolTip) {
            const auto* help = static_cast<QHelpEvent*>(event);
            const QDate date = dateFromPosition(help->pos());
            const auto record = m_attendanceData.constFind(date);
            if (record != m_attendanceData.constEnd() && !record->details.isEmpty()) {
                QToolTip::showText(help->globalPos(),
                                   record->details,
                                   m_tableView->viewport(),
                                   m_dateRects.value(date));
                return true;
            }
        }
        else if (event->type() == QEvent::ContextMenu) {
            const auto* contextMenuEvent = static_cast<QContextMenuEvent*>(event);
            showContextMenu(contextMenuEvent->pos());
            return true;
        }
    }

    return QCalendarWidget::eventFilter(watched, event);
}

void CustomCalendarWidget::changeEvent(QEvent* event)
{
    QCalendarWidget::changeEvent(event);
    if (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::PaletteChange) {
        updateThemeFormats();
    }
}

void CustomCalendarWidget::showContextMenu(const QPoint& pos)
{
    const QDate clickedDate = dateFromPosition(pos);
    if (!clickedDate.isValid() || !m_attendanceData.contains(clickedDate)) {
        return;
    }

    QMenu contextMenu(this);
    QAction* const deleteAction = contextMenu.addAction(u"删除 %1 的记录"_s.arg(clickedDate.toString(u"yyyy-MM-dd"_s)));
    deleteAction->setIcon(style()->standardIcon(QStyle::SP_TrashIcon));

    const QPoint globalPos = m_tableView ? m_tableView->viewport()->mapToGlobal(pos) : mapToGlobal(pos);
    QAction* const selectedAction = contextMenu.exec(globalPos);
    if (selectedAction == deleteAction) {
        emit deleteRequested(clickedDate);
    }
}

QDate CustomCalendarWidget::dateFromPosition(const QPoint& pos) const
{
    // paintCell 已经拿到了 QCalendarWidget 最终用于绘制每个日期的真实 rect。
    // 直接用这些 rect 做命中测试，避免依赖内部 QTableView 的行列、表头和坐标转换细节。
    for (auto it = m_dateRects.constBegin(); it != m_dateRects.constEnd(); ++it) {
        if (it.value().contains(pos)) {
            return it.key();
        }
    }

    return { };
}

void CustomCalendarWidget::updateThemeFormats()
{
    QTextCharFormat weekendFormat;
    weekendFormat.setForeground(AttendanceTheme::weekendForeground(QApplication::palette()));
    setWeekdayTextFormat(Qt::Saturday, weekendFormat);
    setWeekdayTextFormat(Qt::Sunday, weekendFormat);
}
