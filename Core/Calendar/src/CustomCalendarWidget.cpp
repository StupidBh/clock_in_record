#include "Calendar/CustomCalendarWidget.h"
#include "Application/Theme.h"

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
            auto* const year = navigation->findChild<QToolButton*>(u"qt_calendar_yearbutton"_s);
            layout->insertWidget(layout->indexOf(year) + 1, today);
            connect(today, &QPushButton::clicked, this, [this]() {
                setSelectionMode(QCalendarWidget::SingleSelection);
                setSelectedDate(QDate::currentDate());
            });
        }
    }
    updateThemeFormats();

    connect(this, &QCalendarWidget::currentPageChanged, this, [this]() { m_dateRects.clear(); });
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

    QCalendarWidget::paintCell(painter, rect, date);

    const bool isSelected = selectionMode() != QCalendarWidget::NoSelection && date == selectedDate();
    const QPalette calendarPalette = palette();
    const QColor outline = calendarPalette.color(QPalette::Link);
    const bool today = date == QDate::currentDate();

    const auto it = m_attendanceData.constFind(date);
    if (it != m_attendanceData.constEnd()) {
        QPainterStateGuard guard(painter);
        painter->setRenderHint(QPainter::Antialiasing);

        const QTextCharFormat format = dateTextFormat(date);
        QColor background = calendarPalette.color(QPalette::Base);
        if (format.background().style() != Qt::NoBrush) {
            background = format.background().color();
        }

        painter->setClipRect(rect);
        painter->fillRect(rect, background);
        const QRect cellRect = rect.adjusted(1, 1, -1, -1);
        if (isSelected) {
            painter->setPen(QPen(outline, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(cellRect);
        }

        QColor foreground = calendarPalette.color(QPalette::Text);
        if (format.foreground().style() != Qt::NoBrush) {
            foreground = format.foreground().color();
        }
        painter->setPen(foreground);

        QFont dayFont = painter->font();
        dayFont.setWeight(QFont::DemiBold);
        dayFont.setUnderline(today);
        painter->setFont(dayFont);
        const int dayLineHeight = QFontMetrics(dayFont).height();
        const QRect dayRect = cellRect.adjusted(5, 1, -5, 0);
        painter->drawText(dayRect, Qt::AlignLeft | Qt::AlignTop, QString::number(date.day()));

        const CalendarAttendanceData& attendanceData = it.value();
        if (!attendanceData.badge.isEmpty() || attendanceData.excludedFromTarget) {
            QFont statusFont = dayFont;
            statusFont.setWeight(QFont::Normal);
            statusFont.setUnderline(false);
            if (statusFont.pointSizeF() > 0.0) {
                statusFont.setPointSizeF(std::max(7.0, statusFont.pointSizeF() * 0.78));
            }
            painter->setFont(statusFont);
            const QFontMetrics statusMetrics(statusFont);
            const int availableWidth =
                dayRect.width() - QFontMetrics(dayFont).horizontalAdvance(QString::number(date.day())) - 3;
            const QString statusText =
                statusMetrics.elidedText(attendanceData.badge.isEmpty() ? u"不计"_s : attendanceData.badge,
                                         Qt::ElideRight,
                                         availableWidth);
            painter->drawText(dayRect, Qt::AlignRight | Qt::AlignTop, statusText);
        }

        QFont timeFont = dayFont;
        timeFont.setWeight(QFont::Normal);
        timeFont.setUnderline(false);
        if (timeFont.pointSizeF() > 0.0) {
            timeFont.setPointSizeF(std::max(8.0, timeFont.pointSizeF() * 0.9));
        }
        else if (timeFont.pixelSize() > 0) {
            timeFont.setPixelSize(std::max(11, timeFont.pixelSize() - 1));
        }
        painter->setFont(timeFont);

        const QRect timeRect = cellRect.adjusted(2, dayLineHeight + 1, -2, -1);
        const QFontMetrics metrics(timeFont);
        const int lineHeight = qMax(metrics.height(), metrics.lineSpacing());
        if (timeRect.height() < lineHeight) {
            return;
        }
        const QString timeRange = attendanceData.departureTime.isEmpty()
                                      ? attendanceData.arrivalTime
                                      : u"%1 - %2"_s.arg(attendanceData.arrivalTime, attendanceData.departureTime);
        if (metrics.horizontalAdvance(timeRange) <= timeRect.width()) {
            painter->drawText(timeRect, Qt::AlignCenter, timeRange);
        }
        else if (timeRect.height() >= 2 * lineHeight && !attendanceData.departureTime.isEmpty() &&
                 metrics.horizontalAdvance(attendanceData.arrivalTime) <= timeRect.width() &&
                 metrics.horizontalAdvance(attendanceData.departureTime) <= timeRect.width()) {
            const int halfHeight = timeRect.height() / 2;
            const QRect arrivalRect(timeRect.left(), timeRect.top(), timeRect.width(), halfHeight);
            const QRect departureRect(timeRect.left(), timeRect.top() + halfHeight, timeRect.width(), halfHeight);
            painter->drawText(arrivalRect, Qt::AlignCenter, attendanceData.arrivalTime);
            painter->drawText(departureRect, Qt::AlignCenter, attendanceData.departureTime);
        }
        else {
            const auto range = attendanceData.arrivalTime + u"–" + attendanceData.departureTime;
            const bool fits =
                !attendanceData.departureTime.isEmpty() && metrics.horizontalAdvance(range) <= timeRect.width();
            painter->drawText(timeRect,
                              Qt::AlignCenter,
                              fits ? range
                                   : metrics.elidedText(attendanceData.compactText, Qt::ElideRight, timeRect.width()));
        }
        return;
    }

    if (isSelected || today) {
        QPainterStateGuard guard(painter);
        painter->fillRect(rect, calendarPalette.color(QPalette::Base));
        if (isSelected) {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(outline, 2));
            painter->drawRect(rect.adjusted(1, 1, -1, -1));
        }
        QFont label = painter->font();
        label.setUnderline(today);
        label.setBold(today);
        painter->setFont(label);
        painter->setPen(today ? outline : calendarPalette.color(QPalette::Text));
        painter->drawText(rect, Qt::AlignCenter, QString::number(date.day()));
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
    weekendFormat.setForeground(AttendanceTheme::weekendForeground(palette()));
    setWeekdayTextFormat(Qt::Saturday, weekendFormat);
    setWeekdayTextFormat(Qt::Sunday, weekendFormat);
}
