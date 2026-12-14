#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Application/Theme.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/GlobalSettingsDialog.h"
#include "Settings/TimeSettingDialog.h"
#include "Widgets/MonthlyStatisticsPanel.h"
#include "Widgets/TodayAttendancePanel.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QGroupBox>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QProgressBar>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QTableView>
#include <QTextCharFormat>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QWheelEvent>

using namespace UiTest;

namespace {
    void clickMenuAction(QMenu& menu, QAction& action)
    {
        const QPoint localPosition = menu.actionGeometry(&action).center();
        const QPoint globalPosition = menu.mapToGlobal(localPosition);
        QMouseEvent moveEvent(QEvent::MouseMove,
                              localPosition,
                              globalPosition,
                              Qt::NoButton,
                              Qt::NoButton,
                              Qt::NoModifier);
        QApplication::sendEvent(&menu, &moveEvent);
        QMouseEvent pressEvent(QEvent::MouseButtonPress,
                               localPosition,
                               globalPosition,
                               Qt::LeftButton,
                               Qt::LeftButton,
                               Qt::NoModifier);
        QApplication::sendEvent(&menu, &pressEvent);
        QMouseEvent releaseEvent(QEvent::MouseButtonRelease,
                                 localPosition,
                                 globalPosition,
                                 Qt::LeftButton,
                                 Qt::NoButton,
                                 Qt::NoModifier);
        QApplication::sendEvent(&menu, &releaseEvent);
        action.trigger();
        menu.close();
    }

    void sendWheelEvent(QWidget& widget, const int angleDeltaY)
    {
        const QPointF localPosition = widget.rect().center();
        QWheelEvent event(localPosition,
                          widget.mapToGlobal(localPosition.toPoint()),
                          QPoint(),
                          QPoint(0, angleDeltaY),
                          Qt::NoButton,
                          Qt::NoModifier,
                          Qt::NoScrollPhase,
                          false);
        QApplication::sendEvent(&widget, &event);
    }

    void testMainWindowStructure()
    {
        AttendanceMainWindow window;

        auto* const calendar = window.findChild<CustomCalendarWidget*>();
        expectTrue("calendar exists", calendar != nullptr);
        if (calendar) {
            expectTrue("calendar week numbers hidden",
                       calendar->verticalHeaderFormat() == QCalendarWidget::NoVerticalHeader);

            auto* const previousMonthButton = window.findChild<QToolButton*>(u"previousMonth"_s);
            auto* const nextMonthButton = window.findChild<QToolButton*>(u"nextMonth"_s);
            expectTrue("previous month icon has accessible name",
                       previousMonthButton && !previousMonthButton->icon().isNull() &&
                           previousMonthButton->accessibleName() == u"上个月"_s);
            expectTrue("next month icon has accessible name",
                       nextMonthButton && !nextMonthButton->icon().isNull() &&
                           nextMonthButton->accessibleName() == u"下个月"_s);
        }

        auto* const inspector = window.findChild<QScrollArea*>(u"inspectorScrollArea"_s);
        expectTrue("scrollable inspector exists", inspector != nullptr);
        if (inspector) {
            expectTrue("inspector resizes content", inspector->widgetResizable());
            expectTrue("inspector avoids horizontal scrolling",
                       inspector->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff);
            expectTrue("inspector scrolls vertically only as a fallback",
                       inspector->verticalScrollBarPolicy() == Qt::ScrollBarAsNeeded);
        }

        auto* const settingsScrollArea = window.findChild<QScrollArea*>(u"globalSettingsScrollArea"_s);
        expectTrue("global settings scroll area exists", settingsScrollArea != nullptr);
        if (settingsScrollArea) {
            expectTrue("global settings resizes content", settingsScrollArea->widgetResizable());
            expectTrue("global settings avoids horizontal scrolling",
                       settingsScrollArea->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff);
            expectTrue("global settings scrolls vertically as needed",
                       settingsScrollArea->verticalScrollBarPolicy() == Qt::ScrollBarAsNeeded);
        }

        auto* const settingsDialog = window.findChild<QDialog*>(u"globalSettingsDialog"_s);
        expectTrue("settings scroll independently of inspector",
                   settingsDialog && settingsScrollArea && inspector &&
                       settingsScrollArea->window() == settingsDialog && !inspector->isAncestorOf(settingsScrollArea));

        auto* counts = window.findChild<QLabel*>(u"statsWorkDaysValueLabel"_s);
        expectTrue("attendance and target counts displayed", counts && counts->text() == u"0 / 0 天");
        auto* const statisticsValue = window.findChild<QLabel*>(u"statsOvertimeValueLabel"_s);
        expectTrue("structured statistics exist", statisticsValue != nullptr);
        if (statisticsValue) {
            expectTrue("statistics avoid nested group box",
                       qobject_cast<QGroupBox*>(statisticsValue->parentWidget()) == nullptr);
        }

        auto* const todayButton = window.findChild<QPushButton*>(u"todayButton"_s);
        expectTrue("today button exists", todayButton != nullptr);
        if (calendar && todayButton) {
            expectTrue("today button sits in navigation bar",
                       todayButton->parentWidget() == window.findChild<QWidget*>(u"calendarNavigation"_s));
            const QDate today = QDate::currentDate();
            const QDate previousMonth = today.addMonths(-1);
            calendar->setCurrentPage(previousMonth.year(), previousMonth.month());
            calendar->clearDateSelection();
            todayButton->click();
            expectTrue("today button returns to current year", calendar->yearShown() == today.year());
            expectTrue("today button returns to current month", calendar->monthShown() == today.month());
            expectTrue("today button restores date selection",
                       calendar->selectionMode() == QCalendarWidget::SingleSelection);
            expectTrue("today button selects today", calendar->selectedDate() == today);

            QApplication::processEvents();
            auto* const monthButton = window.findChild<QToolButton*>(u"calendarMonth"_s);
            auto* const statisticsPeriod = window.findChild<QLabel*>(u"statisticsPeriodLabel"_s);
            expectTrue("calendar month menu exists", monthButton && monthButton->menu());
            expectTrue("statistics period exists", statisticsPeriod != nullptr);
            if (monthButton && monthButton->menu() && statisticsPeriod) {
                const int targetMonth = today.addMonths(2).month();
                const int previousMonthNumber = today.addMonths(-1).month();
                QAction* originalMonthAction = nullptr;
                QAction* previousMonthAction = nullptr;
                QAction* targetMonthAction = nullptr;
                for (QAction* const action : monthButton->menu()->actions()) {
                    const int month = action->data().toInt();
                    if (month == today.month()) {
                        originalMonthAction = action;
                    }
                    else if (month == previousMonthNumber) {
                        previousMonthAction = action;
                    }
                    else if (month == targetMonth) {
                        targetMonthAction = action;
                    }
                }

                expectTrue("original month action exists", originalMonthAction != nullptr);
                expectTrue("previous month action exists", previousMonthAction != nullptr);
                expectTrue("target month action exists", targetMonthAction != nullptr);
                if (originalMonthAction && previousMonthAction && targetMonthAction) {
                    window.show();
                    QApplication::processEvents();
                    const auto selectMonthFromMenu = [monthButton](QAction* const action) {
                        QTimer::singleShot(10, monthButton->menu(), [menu = monthButton->menu(), action]() {
                            menu->setActiveAction(action);
                            clickMenuAction(*menu, *action);
                        });
                        monthButton->showMenu();
                        QApplication::processEvents();
                    };

                    selectMonthFromMenu(targetMonthAction);
                    expectTrue("month popup selects another month", calendar->monthShown() == targetMonth);
                    expectTrue("month popup preserves date selection",
                               calendar->selectionMode() == QCalendarWidget::SingleSelection);
                    selectMonthFromMenu(previousMonthAction);
                    expectTrue("month popup selects previous month", calendar->monthShown() == previousMonthNumber);
                    expectTrue("reopened month popup preserves date selection",
                               calendar->selectionMode() == QCalendarWidget::SingleSelection);
                    selectMonthFromMenu(originalMonthAction);
                    expectTrue("month popup returns to current month", calendar->monthShown() == today.month());
                    expectTrue("current month popup preserves date selection",
                               calendar->selectionMode() == QCalendarWidget::SingleSelection);

                    const QString originalPeriod = statisticsPeriod->text();
                    targetMonthAction->trigger();
                    expectTrue("month menu changes page synchronously", calendar->monthShown() == targetMonth);
                    expectTrue("month menu defers statistics refresh", statisticsPeriod->text() == originalPeriod);

                    QApplication::processEvents();
                    expectTrue("deferred month refresh uses selected year", calendar->yearShown() == today.year());
                    expectTrue("deferred month refresh uses selected month", calendar->monthShown() == targetMonth);
                    expectTrue("deferred month refresh updates statistics period",
                               statisticsPeriod->text() == u"%1年%2月"_s.arg(today.year()).arg(targetMonth));

                    for (int iteration = 0; iteration < 101; ++iteration) {
                        (iteration % 2 == 0 ? originalMonthAction : targetMonthAction)->trigger();
                    }
                    expectTrue("rapid month menu changes end on latest page", calendar->monthShown() == today.month());
                    expectTrue("rapid month menu changes keep refresh deferred",
                               statisticsPeriod->text() == u"%1年%2月"_s.arg(today.year()).arg(targetMonth));

                    QApplication::processEvents();
                    expectTrue("coalesced month refresh uses latest page",
                               statisticsPeriod->text() == u"%1年%2月"_s.arg(today.year()).arg(today.month()));

                    const QDate maximumDate = calendar->maximumDate();
                    const bool invoked = QMetaObject::invokeMethod(&window,
                                                                   "onMonthChanged",
                                                                   Qt::DirectConnection,
                                                                   Q_ARG(int, maximumDate.year() + 1),
                                                                   Q_ARG(int, maximumDate.month()));
                    expectTrue("out-of-range month change is handled", invoked);
                    expectTrue("out-of-range year is clamped to maximum year",
                               calendar->yearShown() == maximumDate.year());
                    expectTrue("out-of-range year is clamped to maximum month",
                               calendar->monthShown() == maximumDate.month());

                    QApplication::processEvents();
                    expectTrue("clamped month refreshes statistics",
                               statisticsPeriod->text() ==
                                   u"%1年%2月"_s.arg(maximumDate.year()).arg(maximumDate.month()));
                }
            }
        }

        auto* const settingsStatus = window.findChild<QLabel*>(u"settingsStatusLabel"_s);
        expectTrue("settings persistence status exists", settingsStatus != nullptr);

        auto* const settingsToggle = window.findChild<QPushButton*>(u"openSettings"_s);
        expectTrue("settings command exists", settingsToggle && settingsDialog);
        if (settingsToggle && settingsDialog) {
            expectTrue("settings initially hidden", settingsDialog->isHidden());
            window.resize(window.minimumSize());
            window.show();
            settingsDialog->resize(380, 320);
            settingsToggle->click();
            QApplication::processEvents();
            expectTrue("settings opens independently", settingsDialog->isVisible() && settingsDialog->isModal());
            if (inspector && settingsScrollArea) {
                expectTrue("normal window keeps inspector fixed", inspector->verticalScrollBar()->maximum() == 0);
                expectTrue("expanded settings scroll internally",
                           settingsScrollArea->verticalScrollBar()->maximum() > 0);

                auto* const workStartEdit = window.findChild<QTimeEdit*>(u"globalWorkStartEdit"_s);
                auto* const overtimeTarget = window.findChild<QDoubleSpinBox*>(u"targetOvertimeHoursSpinBox"_s);
                expectTrue("global time editor exists", workStartEdit != nullptr);
                expectTrue("overtime target editor exists", overtimeTarget != nullptr);
                if (workStartEdit && overtimeTarget) {
                    expectTrue("time editor cannot gain focus from wheel",
                               workStartEdit->focusPolicy() == Qt::StrongFocus);
                    expectTrue("overtime editor cannot gain focus from wheel",
                               overtimeTarget->focusPolicy() == Qt::StrongFocus);
                    const QTime originalWorkStart = workStartEdit->time();
                    const double originalOvertimeTarget = overtimeTarget->value();
                    workStartEdit->clearFocus();
                    overtimeTarget->clearFocus();
                    settingsScrollArea->verticalScrollBar()->setValue(0);

                    sendWheelEvent(*workStartEdit, -120);
                    expectTrue("unfocused time editor ignores wheel", workStartEdit->time() == originalWorkStart);
                    expectTrue("unfocused editor passes wheel to settings scroll area",
                               settingsScrollArea->verticalScrollBar()->value() > 0);

                    sendWheelEvent(*overtimeTarget, 120);
                    expectTrue("unfocused overtime editor ignores wheel",
                               overtimeTarget->value() == originalOvertimeTarget);

                    settingsScrollArea->ensureWidgetVisible(workStartEdit);
                    settingsDialog->activateWindow();
                    workStartEdit->setFocus();
                    QElapsedTimer wait;
                    wait.start();
                    while (!workStartEdit->hasFocus() && wait.elapsed() < 2000) {
                        QApplication::processEvents(QEventLoop::AllEvents, 20);
                    }
                    expectTrue("focused wheel test acquired editor focus",
                               settingsDialog->isActiveWindow() && workStartEdit->hasFocus());
                    workStartEdit->setCurrentSection(QDateTimeEdit::MinuteSection);
                    sendWheelEvent(*workStartEdit, 120);
                    expectTrue("focused time editor accepts wheel", workStartEdit->time() != originalWorkStart);
                    workStartEdit->setTime(originalWorkStart);
                    workStartEdit->setTime(QTime(23, 59));
                    QApplication::processEvents();
                    auto* error = settingsDialog->findChild<QLabel*>(u"settingsErrorLabel"_s);
                    settingsScrollArea->verticalScrollBar()->setValue(
                        settingsScrollArea->verticalScrollBar()->maximum());
                    expectTrue("invalid schedule visible outside scroll area",
                               error && error->isVisible() && !error->visibleRegion().isEmpty() &&
                                   !settingsScrollArea->isAncestorOf(error) &&
                                   workStartEdit->property("validationError").toBool());
                    settingsDialog->reject();
                    settingsToggle->click();
                    expectTrue("reopening restores saved schedule",
                               workStartEdit->time() == originalWorkStart && error->isHidden() &&
                                   !window.findChild<QTimer*>(u"globalSettingsSaveTimer"_s)->isActive());
                }

                settingsDialog->close();
                inspector->setMaximumHeight(200);
                QApplication::processEvents(); // Finish the settings rollback before installing the long report.
                MonthlyReport longReport;
                longReport.month = QDate(2026, 1, 1);
                for (int i = 0; i < 31; ++i) {
                    longReport.days.insert(longReport.month.addDays(i), std::nullopt);
                }
                longReport.totals.workDays = 1;
                longReport.totals.overtimeMinutes = 90;
                longReport.rules.targetMinutesPerDay = 60;
                window.findChild<MonthlyStatisticsPanel*>()->setReport(longReport);
                QApplication::processEvents();
                auto* count = window.findChild<QLabel*>(u"unreadableCount"_s);
                expectTrue("unreadable summary remains above the scroll area",
                           count && !inspector->isAncestorOf(count) && !count->visibleRegion().isEmpty() &&
                               count->text().contains(u"31"));
                auto* bar = inspector->findChild<QProgressBar*>(u"targetProgress"_s);
                auto* percent = inspector->findChild<QLabel*>(u"targetPercent"_s);
                expectTrue("over target retains actual percent",
                           bar && bar->value() == 100 && percent && percent->text() == u"150%");
                auto* warning = inspector->findChild<QLabel*>(u"unreadableDatesLabel"_s);
                inspector->verticalScrollBar()->setValue(inspector->verticalScrollBar()->maximum());
                expectTrue("long unreadable list enables inspector fallback scrolling",
                           inspector->verticalScrollBar()->maximum() > 0 && warning->isVisible() &&
                               warning->height() >= warning->heightForWidth(warning->width()) &&
                               warning->mapTo(inspector->viewport(), warning->rect().bottomLeft()).y() <
                                   inspector->viewport()->height());
            }
        }
    }

    void testCalendarNavigation()
    {
        AttendanceMainWindow window;
        window.resize(window.minimumSize());
        window.show();
        auto* calendar = window.findChild<CustomCalendarWidget*>();
        auto* year = window.findChild<QSpinBox*>(u"calendarYear"_s);
        auto* month = window.findChild<QToolButton*>(u"calendarMonth"_s);
        auto* next = window.findChild<QToolButton*>(u"nextMonth"_s);
        auto* previous = window.findChild<QToolButton*>(u"previousMonth"_s);
        auto* table = calendar->findChild<QTableView*>();
        calendar->setSelectedDate(QDate(2024, 1, 31));
        next->click();
        QApplication::processEvents();
        expectTrue("leap month clamps selection", calendar->selectedDate() == QDate(2024, 2, 29));
        year->setFocus();
        year->setValue(2025);
        QApplication::processEvents();
        expectTrue("changing years clamps leap day", calendar->selectedDate() == QDate(2025, 2, 28));
        expectTrue("year editor has dedicated space",
                   year->isVisible() && month->isVisible() && !year->geometry().intersects(month->geometry()) &&
                       !year->geometry().intersects(next->geometry()));
        const auto checkEnter = [&](QDate expected) {
            table->setFocus();
            QApplication::processEvents();
            bool opened = false;
            QTimer::singleShot(0, &window, [&]() {
                if (auto* dialog = qobject_cast<TimeSettingDialog*>(QApplication::activeModalWidget())) {
                    opened = dialog->windowTitle().contains(expected.toString(Qt::ISODate));
                    dialog->reject();
                }
            });
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(table, &enter);
            expectTrue("enter edits the date on the displayed page", opened);
        };
        checkEnter(QDate(2025, 2, 28));
        calendar->setSelectedDate(QDate(2026, 6, 10));
        next->click();
        checkEnter(QDate(2026, 7, 10));
        calendar->setCurrentPage(2027, 1);
        checkEnter(QDate(2027, 1, 10));
        calendar->setSelectedDate(calendar->minimumDate());
        expectTrue("cannot step before minimum month", !previous->isEnabled());
        calendar->setSelectedDate(calendar->maximumDate());
        expectTrue("cannot step past maximum month", !next->isEnabled());
    }

    void testCalendarCellPresentation()
    {
        const QFontMetrics metrics(qApp->font());
        AttendanceRecord overnight;
        overnight.nextDay = true;
        overnight.departureTime = QTime(1, 0);
        overnight.needAverageCal = false;
        const auto cell = CalendarPresentation::describe(overnight, { }, false);
        const auto layout = [&](int badge, int width) {
            return CalendarPresentation::layout(cell, badge, QSize(width, metrics.height() + 3), metrics, metrics);
        };
        const int width = metrics.horizontalAdvance(u"次01:00"_s);
        expectTrue("overnight badge takes priority",
                   layout(metrics.horizontalAdvance(u"次日"_s), width).badge == u"次日");
        expectTrue("narrow overnight exit", layout(0, width).body == u"次01:00");
        expectTrue("tiny overnight indicator", layout(0, width - 1).body == u"+1");
        CustomCalendarWidget calendar;
        calendar.setFirstDayOfWeek(Qt::Monday);
        calendar.setCurrentPage(2026, 6);
        calendar.clearDateSelection();
        calendar.resize(420, 340);
        calendar.show();
        QApplication::processEvents();
        auto* table = calendar.findChild<QTableView*>();
        auto* viewport = table->viewport();
        const auto rect = table->visualRect(table->model()->index(2, 0));
        const auto grab = [&]() {
            return viewport->grab(rect).toImage();
        };
        calendar.replaceAttendanceData({ }, { }, QDate(2026, 6, 1));
        const auto before = grab();
        calendar.replaceAttendanceData({ }, { }, QDate(2026, 6, 2));
        const auto after = grab();
        expectTrue("midnight moves highlight even with no records", before != after);
        const auto pos = rect.center().toPointF();
        QMouseEvent move(QEvent::MouseMove,
                         pos,
                         viewport->mapToGlobal(pos),
                         Qt::NoButton,
                         Qt::NoButton,
                         Qt::NoModifier);
        QApplication::sendEvent(viewport, &move);
        expectTrue("hover outlines the date", grab() != after);
        AttendanceTheme::apply(*qApp, Qt::ColorScheme::Dark);
        QApplication::processEvents();
        QApplication::sendEvent(viewport, &move);
        const auto dark = grab();
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(viewport, &leave);
        expectTrue("hover clears after theme change", grab() != dark);
        AttendanceTheme::apply(*qApp, Qt::ColorScheme::Light);
    }

    void testCalendarPresentationSnapshot()
    {
        QSettings settings;
        settings.clear();

        CustomCalendarWidget calendarProbe;
        const QDate currentMonth(2026, 6, 1); // Monday: Qt displays a full week of May.
        const QDate adjacentDate(2026, 5, 25);
        const QDate distantDate = currentMonth.addMonths(3);
        const QDate maximumDate = calendarProbe.maximumDate();

        const WorkSchedule schedule;
        for (const QDate date : { currentMonth, adjacentDate, distantDate, maximumDate }) {
            AttendanceRecord record = AttendanceRecords::createRecord(date, schedule);
            record.arrivalTime = QTime(8, 30);
            record.departureTime = QTime(18, 30);
            record.needAverageCal = date != adjacentDate;
            expectTrue("calendar snapshot record save", AttendanceSettings::saveRecord(settings, date, record));
        }

        {
            AttendanceMainWindow window;
            auto* const calendar = window.findChild<CustomCalendarWidget*>();
            expectTrue("calendar snapshot widget exists", calendar != nullptr);
            if (calendar) {
                expectTrue("calendar only selects ISO dates",
                           calendar->minimumDate() == QDate(1, 1, 1) && maximumDate == QDate(9999, 12, 31));
                window.resize(window.minimumSize());
                window.show();
                calendar->setCurrentPage(currentMonth.year(), currentMonth.month());
                QApplication::processEvents();
                expectFalse("current month record has a date format", calendar->dateTextFormat(currentMonth).isEmpty());
                expectFalse("visible adjacent record has a date format",
                            calendar->dateTextFormat(adjacentDate).isEmpty());

                auto* const table = calendar->findChild<QTableView*>();
                expectTrue("calendar date table exists", table != nullptr);
                if (table) {
                    const QPoint pos = table->visualRect(table->model()->index(1, 0)).center();
                    QHelpEvent hover(QEvent::ToolTip, pos, table->viewport()->mapToGlobal(pos));
                    QApplication::sendEvent(table->viewport(), &hover);
                    expectTrue("excluded day explains compact badge and work",
                               QToolTip::text().contains(u"不计入加班目标") && QToolTip::text().contains(u"实际工时"));
                    QToolTip::hideText();
                    calendar->setSelectedDate(currentMonth.addDays(1));
                    QApplication::processEvents();
                    const auto emptyCell = table->visualRect(table->model()->index(2, 1));
                    const auto emptyImage = table->viewport()->grab(emptyCell).toImage();
                    expectTrue("selection leaves empty cells unfilled",
                               emptyImage.pixelColor(emptyImage.rect().center()) ==
                                   qApp->palette().color(QPalette::Base));
                    calendar->setSelectedDate(currentMonth);
                    QApplication::processEvents();
                    const auto cell = table->visualRect(table->model()->index(2, 0));
                    expectTrue("compact weekday header", table->rowHeight(0) < cell.height());
                    const auto image = table->viewport()->grab(cell).toImage();
                    expectTrue("selection retains attendance background",
                               image.pixelColor(image.width() - 7, image.height() / 2) ==
                                   calendar->dateTextFormat(currentMonth).background().color());
                    calendar->clearDateSelection();
                    table->setFocus();
                    bool opened = false;
                    QTimer::singleShot(0, &window, [&]() {
                        auto* editor = qobject_cast<TimeSettingDialog*>(QApplication::activeModalWidget());
                        if (editor) {
                            opened = editor->windowTitle().contains(currentMonth.toString(Qt::ISODate));
                            editor->reject();
                        }
                    });
                    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                    QApplication::sendEvent(table, &enter);
                    QApplication::processEvents();
                    expectTrue("enter opens selected date after focus returns", opened);
                }

                calendar->setCurrentPage(distantDate.year(), distantDate.month());
                QApplication::processEvents();

                expectTrue("old month date format is cleared", calendar->dateTextFormat(currentMonth).isEmpty());
                expectFalse("new month record has a date format", calendar->dateTextFormat(distantDate).isEmpty());

                calendar->setCurrentPage(maximumDate.year(), maximumDate.month());
                QApplication::processEvents();

                expectTrue("previous month date format is cleared", calendar->dateTextFormat(distantDate).isEmpty());
                expectFalse("maximum date record has a date format", calendar->dateTextFormat(maximumDate).isEmpty());
            }
        }

        settings.clear();
    }

    void testSettingsPreviewAndRecovery()
    {
        QSettings storage;
        storage.clear();
        AttendanceMainWindow window;
        auto* button = window.findChild<QPushButton*>(u"openSettings"_s);
        auto* dialog = window.findChild<GlobalSettingsDialog*>();
        auto* start = dialog->findChild<QTimeEdit*>(u"globalWorkStartEdit"_s);
        auto* end = dialog->findChild<QTimeEdit*>(u"globalWorkEndEdit"_s);
        auto* error = dialog->findChild<QLabel*>(u"settingsErrorLabel"_s);
        button->click();
        QApplication::processEvents();
        expectTrue("paired time fields share one row",
                   start->y() == end->y() && start->x() + start->width() < end->x());
        start->setTime(QTime(8, 0));
        end->setTime(QTime(7, 0));
        expectTrue("invalid end cannot enter preview", dialog->settings().schedule.workEndTime == QTime(18, 0));
        dialog->reject();
        expectTrue("invalid draft rolls back all fields", dialog->settings().schedule.workStartTime == QTime(9, 0));

        const auto version = u"metadata/storageVersion"_s;
        const auto previous = storage.value(version);
        storage.setValue(version, 999);
        button->click();
        start->setTime(QTime(8, 15));
        dialog->accept();
        expectTrue("write failure visible after closing", !button->toolTip().isEmpty() && !error->isHidden());
        storage.setValue(version, previous);
        button->click();
        start->setTime(QTime(8, 30));
        dialog->accept();
        expectTrue("successful retry clears both warnings", button->toolTip().isEmpty() && error->isHidden());
        expectTrue("closing flushes valid settings",
                   AttendanceSettings::loadGlobalSettings(QSettings { }).schedule.workStartTime == QTime(8, 30));
        storage.clear();
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"ApplicationUiTests"_s,
               { testMainWindowStructure,
                 testCalendarNavigation,
                 testCalendarCellPresentation,
                 testCalendarPresentationSnapshot,
                 testSettingsPreviewAndRecovery });
}
