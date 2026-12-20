#include "Calendar/CustomCalendarWidget.h"
#include "Application/Theme.h"

#include <QApplication>
#include <QFontMetrics>
#include <QHeaderView>
#include <QHelpEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainterStateGuard>
#include <QTableView>
#include <QTextCharFormat>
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

    setNavigationBarVisible(false);
    updateThemeFormats();

    connect(this, &QCalendarWidget::currentPageChanged, this, [this]() { m_hoveredDate = { }; });
}

void CustomCalendarWidget::replaceAttendanceData(QMap<QDate, CalendarAttendanceData> attendanceData,
                                                 const QMap<QDate, QTextCharFormat>& dateFormats,
                                                 const QDate today)
{
    if (today != m_today) {
        const auto previous = std::exchange(m_today, today);
        updateCell(previous);
        updateCell(today);
    }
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

QDate CustomCalendarWidget::firstGridDate() const
{
    const QDate first(yearShown(), monthShown(), 1);
    const int offset = (first.dayOfWeek() - firstDayOfWeek() + 7) % 7;
    // Qt shows the preceding week when the month starts in column zero.
    return first.addDays(offset == 0 ? -7 : -offset);
}

void CustomCalendarWidget::paintCell(QPainter* painter, const QRect& rect, const QDate date) const
{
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
    const bool today = date == m_today;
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
    const int dayLineHeight = qBound(12, (rect.height() - 5) / 2, qMax(12, dayMetrics.height()));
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
    QFont badgeFont = dayFont;
    badgeFont.setWeight(QFont::Normal);
    QFont bodyFont = badgeFont;
    if (dayFont.pointSizeF() > 0.0) {
        badgeFont.setPointSizeF(std::max(7.0, dayFont.pointSizeF() * 0.78));
        bodyFont.setPointSizeF(rect.height() < 36 ? 7.5 : std::max(8.0, dayFont.pointSizeF() * 0.9));
    }
    QRect badgeRect(numberRect.right() + 3, dayRect.top(), dayRect.width() - numberRect.width() - 2, dayLineHeight);
    const int reserve = it->nextDay ? QFontMetrics(badgeFont).horizontalAdvance(u"+1"_s) : 0;
    const auto icon = [&](QColor color, auto draw) {
        if (badgeRect.width() < 13 + reserve) {
            return;
        }
        QPainterStateGuard iconGuard(painter);
        painter->translate(badgeRect.right() - 6, badgeRect.center().y());
        painter->setPen(QPen(color, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        draw();
        badgeRect.adjust(0, 0, -14, 0);
    };
    if (it->attention) {
        const auto color = AttendanceTheme::attendanceForeground(
            colors,
            it->tone == AttendanceTheme::DayTone::Pending ? it->tone : AttendanceTheme::DayTone::Short);
        icon(color, [&] {
            painter->drawPolygon(QPolygon { { 0, -5 }, { -5, 4 }, { 5, 4 } });
            painter->drawLine(0, -1, 0, 0);
            painter->drawPoint(0, 2);
        });
    }
    if (it->hasNote) {
        icon(foreground, [&] {
            painter->drawRoundedRect(QRect(-4, -5, 8, 10), 1, 1);
            painter->drawLine(-2, -2, 2, -2);
            painter->drawLine(-2, 1, 1, 1);
        });
    }
    if (it->meal) {
        icon(foreground, [&] {
            painter->drawRoundedRect(QRect(-5, -2, 8, 6), 2, 2);
            painter->drawArc(QRect(1, -2, 5, 5), -90 * 16, 180 * 16);
            painter->drawLine(-2, -5, -2, -4);
        });
    }
    const QRect bodyRect = cellRect.adjusted(2, dayLineHeight + inset, -2, -1);
    const auto text = CalendarPresentation::layout(*it,
                                                   badgeRect.width(),
                                                   bodyRect.size(),
                                                   QFontMetrics(badgeFont),
                                                   QFontMetrics(bodyFont));
    painter->setFont(badgeFont);
    painter->drawText(badgeRect, Qt::AlignRight | Qt::AlignVCenter, text.badge);
    painter->setFont(bodyFont);
    painter->drawText(bodyRect, Qt::AlignCenter, text.body);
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
                // Paging can move Qt's current index without changing selectedDate().
                const QRect cell = m_tableView->visualRect(m_tableView->currentIndex());
                const auto focused = dateFromPosition(cell.center());
                const QDate first(yearShown(), monthShown(), 1);
                const auto date = focused.year() == yearShown() && focused.month() == monthShown()
                                      ? focused
                                      : first.addDays(qMin(selectedDate().day(), first.daysInMonth()) - 1);
                setSelectedDate(date);
                emit editRequested(date);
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
                                   m_tableView->visualRect(m_tableView->indexAt(help->pos())));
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
    if (!clickedDate.isValid() || !m_attendanceData.contains(clickedDate) ||
        !m_attendanceData.value(clickedDate).canDelete) {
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
    const auto index = m_tableView->indexAt(pos);
    const int row = index.row() - (horizontalHeaderFormat() == NoHorizontalHeader ? 0 : 1);
    const int column = index.column() - (verticalHeaderFormat() == NoVerticalHeader ? 0 : 1);
    if (row < 0 || column < 0) {
        return { };
    }
    const auto date = firstGridDate().addDays(7 * row + column);
    return date >= minimumDate() && date <= maximumDate() ? date : QDate();
}

void CustomCalendarWidget::updateThemeFormats()
{
    QTextCharFormat weekendFormat;
    weekendFormat.setForeground(AttendanceTheme::weekendForeground(QApplication::palette()));
    setWeekdayTextFormat(Qt::Saturday, weekendFormat);
    setWeekdayTextFormat(Qt::Sunday, weekendFormat);
}
