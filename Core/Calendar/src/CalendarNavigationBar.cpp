#include "Calendar/CalendarNavigationBar.h"
#include "Application/Theme.h"

#include <QButtonGroup>
#include <QCalendarWidget>
#include <QHBoxLayout>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>

using namespace Qt::StringLiterals;

CalendarNavigationBar::CalendarNavigationBar(QCalendarWidget& calendar, QWidget* parent) :
    QWidget(parent)
{
    setObjectName(u"calendarNavigation"_s);
    setAttribute(Qt::WA_StyledBackground);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(AttendanceTheme::SmallGap);
    const auto selectMonth = [&calendar](const QDate first) {
        if (!first.isValid()) {
            return;
        }
        const int day = qMin(calendar.selectedDate().day(), first.daysInMonth());
        calendar.setSelectionMode(QCalendarWidget::SingleSelection);
        calendar.setSelectedDate(first.addDays(day - 1));
    };
    const auto arrow = [&](const int step, const QString& name, const QString& text) {
        auto* button = new QToolButton();
        button->setObjectName(name);
        button->setAccessibleName(text);
        button->setToolTip(text);
        button->setProperty("calendarMonthArrow", true);
        AttendanceTheme::setButtonIcon(*button, step < 0 ? u"chevron-left"_s : u"chevron-right"_s);
        layout->addWidget(button);
        connect(button, &QToolButton::clicked, this, [&calendar, selectMonth, step]() {
            selectMonth(QDate(calendar.yearShown(), calendar.monthShown(), 1).addMonths(step));
        });
        return button;
    };
    auto* previous = arrow(-1, u"previousMonth"_s, u"上个月"_s);
    auto* year = new QSpinBox();
    year->setObjectName(u"calendarYear"_s);
    year->setAccessibleName(u"年份"_s);
    year->setRange(calendar.minimumDate().year(), calendar.maximumDate().year());
    year->setKeyboardTracking(false);
    year->setFocusPolicy(Qt::StrongFocus);
    year->setAlignment(Qt::AlignCenter);
    layout->addWidget(year);
    connect(year, &QSpinBox::valueChanged, this, [&calendar, selectMonth](const int value) {
        selectMonth(QDate(value, calendar.monthShown(), 1));
    });
    auto* month = new QToolButton();
    month->setObjectName(u"calendarMonth"_s);
    month->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(month);
    for (int number = 1; number <= 12; ++number) {
        auto* action = menu->addAction(u"%1月"_s.arg(number));
        action->setData(number);
        connect(action, &QAction::triggered, this, [&calendar, selectMonth, number]() {
            selectMonth(QDate(calendar.yearShown(), number, 1));
        });
    }
    month->setMenu(menu);
    layout->addWidget(month);
    auto* next = arrow(1, u"nextMonth"_s, u"下个月"_s);
    const auto sync = [=, &calendar](const int y, const int m) {
        const QSignalBlocker blocker(year);
        year->setValue(y);
        month->setText(u"%1月"_s.arg(m));
        const QDate first(y, m, 1);
        previous->setEnabled(first > calendar.minimumDate());
        next->setEnabled(first.addMonths(1) <= calendar.maximumDate());
    };
    connect(&calendar, &QCalendarWidget::currentPageChanged, this, sync);
    sync(calendar.yearShown(), calendar.monthShown());

    auto* today = new QPushButton(u"今天"_s);
    today->setObjectName(u"todayButton"_s);
    today->setToolTip(u"返回并选中今天"_s);
    layout->addWidget(today);
    connect(today, &QPushButton::clicked, this, [&calendar]() {
        calendar.setSelectionMode(QCalendarWidget::SingleSelection);
        calendar.setSelectedDate(QDate::currentDate());
    });
    layout->addStretch();
    auto* viewModes = new QHBoxLayout();
    viewModes->setSpacing(0);
    auto* modes = new QButtonGroup(this);
    auto* punches = new QPushButton(u"打卡"_s);
    punches->setObjectName(u"punchView"_s);
    m_hours = new QPushButton(u"工时"_s);
    m_hours->setObjectName(u"hoursView"_s);
    for (auto* button : { punches, m_hours }) {
        button->setProperty("role", u"segment"_s);
        button->setCheckable(true);
        modes->addButton(button);
        viewModes->addWidget(button);
    }
    punches->setChecked(true);
    punches->setToolTip(u"查看打卡时间"_s);
    m_hours->setToolTip(u"查看实际工时与加班或缺口"_s);
    layout->addLayout(viewModes);
    connect(m_hours, &QPushButton::toggled, this, &CalendarNavigationBar::viewChanged);
}

bool CalendarNavigationBar::showsHours() const
{
    return m_hours->isChecked();
}
