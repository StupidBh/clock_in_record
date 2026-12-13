#include "Application/AttendanceMainWindow.h"
#include "Application/Theme.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/GlobalSettingsDialog.h"
#include "Settings/TimeSettingDialog.h"
#include "Widgets/MonthlyStatisticsPanel.h"
#include "Widgets/TodayAttendancePanel.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFile>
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
#include <QSizePolicy>
#include <QSpinBox>
#include <QSystemTrayIcon>
#include <QTableView>
#include <QTemporaryDir>
#include <QTextCharFormat>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QWheelEvent>

#include <iostream>

using namespace Qt::StringLiterals;

namespace {
    int failures = 0;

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

    bool clickWithoutUnexpectedMessageBox(QAbstractButton& button)
    {
        bool messageBoxShown = false;
        QTimer messageBoxGuard;
        messageBoxGuard.setSingleShot(true);
        QObject::connect(&messageBoxGuard, &QTimer::timeout, &button, [&messageBoxShown]() {
            for (QWidget* const widget : QApplication::topLevelWidgets()) {
                if (auto* const messageBox = qobject_cast<QMessageBox*>(widget)) {
                    messageBoxShown = true;
                    messageBox->reject();
                }
            }
        });

        messageBoxGuard.start(100);
        button.click();
        messageBoxGuard.stop();
        return !messageBoxShown;
    }

    void expectTrue(const char* name, const bool value)
    {
        if (value) {
            return;
        }

        std::cerr << name << ": expected true\n";
        failures++;
    }

    void expectFalse(const char* name, const bool value)
    {
        expectTrue(name, !value);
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

    void testRecordActions()
    {
        QSettings settings;
        settings.clear();

        const QDate date(2026, 8, 21);
        TimeSettingDialog newRecordDialog(date);
        auto* const newRecordDeleteButton = newRecordDialog.findChild<QPushButton*>(u"deleteRecordButton"_s);
        expectTrue("new record delete button exists", newRecordDeleteButton != nullptr);
        if (newRecordDeleteButton) {
            expectTrue("new record delete button hidden", newRecordDeleteButton->isHidden());
        }

        auto* const saveButton = newRecordDialog.findChild<QPushButton*>(u"primaryButton"_s);
        expectTrue("save button exists", saveButton != nullptr);
        if (saveButton) {
            expectTrue("save uses embedded icon",
                       saveButton->property("lucideIcon").toString() == u"save" &&
                           !saveButton->icon().pixmap(16, 16).isNull());
            expectTrue("dialog save avoids unexpected message box", clickWithoutUnexpectedMessageBox(*saveButton));
            expectTrue("dialog save stores record", AttendanceSettings::hasRecord(settings, date));
        }

        AttendanceSettings::GlobalSettings changedRules;
        changedRules.schedule.workStartTime = QTime(8, 0);
        changedRules.schedule.lunchBreakStart = QTime(12, 0);
        expectTrue("change defaults after recording", AttendanceSettings::saveGlobalSettings(settings, changedRules));
        TimeSettingDialog existingRecordDialog(date);
        auto* const existingRecordDeleteButton = existingRecordDialog.findChild<QPushButton*>(u"deleteRecordButton"_s);
        expectTrue("existing record delete button exists", existingRecordDeleteButton != nullptr);
        if (existingRecordDeleteButton) {
            expectTrue("existing record delete button shown", !existingRecordDeleteButton->isHidden());
            expectTrue("delete uses embedded icon",
                       existingRecordDeleteButton->property("lucideIcon").toString() == u"trash-2" &&
                           !existingRecordDeleteButton->icon().pixmap(16, 16).isNull());
        }

        auto* const resultLabel = existingRecordDialog.findChild<QLabel*>(u"calculationResultLabel"_s);
        expectTrue("calculation result label exists", resultLabel != nullptr);
        if (resultLabel) {
            expectFalse("calculation result avoids log syntax", resultLabel->text().contains(u"["_s));
        }

        expectTrue("structured actual work metric exists",
                   existingRecordDialog.findChild<QLabel*>(u"actualWorkValueLabel"_s) != nullptr);

        auto* const cancelButton = existingRecordDialog.findChild<QPushButton*>(u"cancelButton"_s);
        auto* const existingSaveButton = existingRecordDialog.findChild<QPushButton*>(u"primaryButton"_s);
        expectTrue("cancel button exists", cancelButton != nullptr);
        if (cancelButton) {
            expectTrue("cancel button avoids legacy icon", cancelButton->icon().isNull());
        }

        if (existingRecordDeleteButton) {
            existingRecordDialog.show();
            QApplication::processEvents();
            auto* details = existingRecordDialog.findChild<QWidget*>(u"scheduleDetails"_s);
            auto* toggle = details ? details->findChild<QToolButton*>() : nullptr;
            expectTrue("record shows saved standard hours", toggle && toggle->text().contains(u"09:00–18:00"));
            if (toggle) {
                const auto breaks = details->findChildren<QLabel*>();
                expectTrue("break details start collapsed", breaks.size() == 2 && !breaks.first()->isVisible());
                toggle->click();
                QStringList visibleBreaks;
                for (const auto* label : breaks) {
                    if (label->isVisible()) {
                        visibleBreaks.append(label->text().simplified());
                    }
                }
                expectTrue("break details use saved ranges",
                           visibleBreaks.contains(u"午休 12:30–13:30"_s) &&
                               visibleBreaks.contains(u"晚休 18:00–18:30"_s));
            }
            if (cancelButton && existingSaveButton) {
                expectTrue("delete action stays left of cancel", existingRecordDeleteButton->x() < cancelButton->x());
                expectTrue("save action stays rightmost", cancelButton->x() < existingSaveButton->x());
            }
            bool unexpectedDeleteMessage = false;
            QTimer deleteMessageGuard;
            QObject::connect(&deleteMessageGuard,
                             &QTimer::timeout,
                             existingRecordDeleteButton,
                             [&unexpectedDeleteMessage]() {
                                 for (QWidget* const widget : QApplication::topLevelWidgets()) {
                                     if (auto* const messageBox = qobject_cast<QMessageBox*>(widget)) {
                                         if (QAbstractButton* const yesButton = messageBox->button(QMessageBox::Yes)) {
                                             yesButton->click();
                                         }
                                         else {
                                             unexpectedDeleteMessage = true;
                                             messageBox->reject();
                                         }
                                     }
                                 }
                             });
            deleteMessageGuard.start(50);
            existingRecordDeleteButton->click();
            deleteMessageGuard.stop();
            expectFalse("dialog delete avoids unexpected message box", unexpectedDeleteMessage);
            expectFalse("dialog delete removes record", AttendanceSettings::hasRecord(settings, date));
        }

        settings.clear();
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
            AttendanceRecord record = AttendanceSettings::createRecord(date, schedule);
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

    void testPendingScheduleSnapshot()
    {
        QSettings settings;
        settings.clear();
        const QDate date(2026, 6, 2);
        AttendanceMainWindow window;
        auto* const start = window.findChild<QTimeEdit*>(u"globalWorkStartEdit"_s);
        auto* const calendar = window.findChild<CustomCalendarWidget*>();
        expectTrue("schedule editor and calendar exist", start && calendar);
        if (!start || !calendar) {
            return;
        }
        start->setTime(QTime(8, 30));
        expectTrue("schedule still pending on date click",
                   AttendanceSettings::loadGlobalSettings(settings).schedule.workStartTime == QTime(9, 0));
        QTimer::singleShot(0, &window, [&window]() {
            auto* const dialog = window.findChild<TimeSettingDialog*>();
            expectTrue("date click opened record editor", dialog != nullptr);
            if (dialog) {
                auto* const save = dialog->findChild<QPushButton*>(u"primaryButton"_s);
                expectTrue("pending schedule can save", save && clickWithoutUnexpectedMessageBox(*save));
                dialog->close();
            }
        });
        calendar->clicked(date);
        const auto stored = AttendanceSettings::loadRecord(settings, date, { });
        expectTrue("date click saves pending schedule as snapshot",
                   stored && stored->schedule.workStartTime == QTime(8, 30) && stored->arrivalTime == QTime(8, 30));
    }

    void testCorruptRecordDialog()
    {
        QSettings settings;
        settings.clear();
        const QDate date(2026, 6, 3);
        const QString group = date.toString(Qt::ISODate);
        for (const QString& marker : { u"/activeSlot"_s, u"/complete"_s }) {
            settings.setValue(group + marker, marker == u"/activeSlot" ? QVariant(0) : QVariant(true));
            const auto record = AttendanceSettings::loadRecord(settings, date, { });
            expectTrue("committed unreadable record is corrupt",
                       !record && record.error() == AttendanceSettings::RecordReadError::Corrupt);
            TimeSettingDialog dialog(date);
            expectTrue("unreadable record has no invented schedule", !dialog.findChild<QWidget*>(u"scheduleDetails"_s));
            auto* const save = dialog.findChild<QPushButton*>(u"primaryButton"_s);
            auto* const warning = dialog.findChild<QLabel*>(u"calculationResultLabel"_s);
            expectTrue("corrupt record warns and blocks save",
                       warning && warning->text().contains(u"损坏") && save && !save->isEnabled());
            expectFalse("storage refuses corrupt overwrite", AttendanceSettings::saveRecord(settings, date, { }));
            expectTrue("corrupt record remains intact", settings.contains(group + marker));
            settings.clear();
        }
    }

    void testIncompleteMonth()
    {
        QSettings settings;
        settings.clear();
        const QDate date = QDate::currentDate();
        const QDate first(date.year(), date.month(), 1);
        settings.setValue(first.toString(Qt::ISODate) + u"/activeSlot", 0);
        AttendanceRecord valid;
        valid.departureTime = QTime(21, 0);
        expectTrue("save readable neighbor", AttendanceSettings::saveRecord(settings, first.addDays(1), valid));
        AttendanceMainWindow window;
        auto* warning = window.findChild<QLabel*>(u"unreadableDatesLabel"_s);
        auto* meal = window.findChild<QLabel*>(u"statsMealValueLabel"_s);
        expectTrue("partial month lists affected date",
                   warning && !warning->isHidden() && warning->text().contains(first.toString(Qt::ISODate)));
        expectTrue("partial month still counts readable records", meal && meal->text() == u"1次");
        window.show();
        for (const auto scheme : { Qt::ColorScheme::Dark, Qt::ColorScheme::Light }) {
            AttendanceTheme::apply(*qApp, scheme);
            QApplication::processEvents();
            expectTrue("existing report links follow theme",
                       warning->text().contains(qApp->palette().color(QPalette::Link).name()));
        }
        auto* calendar = window.findChild<CustomCalendarWidget*>();
        calendar->showNextMonth();
        QApplication::processEvents();
        expectTrue("other month has no warning", warning && warning->isHidden());
    }

    void testExportMonthlyCsv()
    {
        QTemporaryDir directory;
        QSettings settings;
        settings.clear();
        const QDate day(2024, 2, 29);
        expectTrue("seed export month", AttendanceSettings::saveRecord(settings, day, { }));
        AttendanceMainWindow window;
        window.resize(720, 520);
        window.show();
        auto* calendar = window.findChild<CustomCalendarWidget*>();
        auto* button = window.findChild<QPushButton*>(u"exportMonthlyCsvButton"_s);
        expectTrue("export available at minimum size",
                   button && button->isVisible() && calendar && directory.isValid());
        if (!button || !calendar || !directory.isValid()) {
            return;
        }
        calendar->setCurrentPage(day.year(), day.month());
        const QString path = directory.filePath(u"考勤.csv"_s);
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = window.findChild<QFileDialog*>();
            expectTrue("save dialog suggests selected month",
                       dialog && dialog->selectedFiles().value(0).endsWith(u"考勤-2024-02.csv"));
            if (dialog) {
                dialog->selectFile(path);
                QMetaObject::invokeMethod(dialog, "accept");
            }
        });
        button->click();
        QFile file(path);
        expectTrue("export saved to selected path",
                   file.open(QIODevice::ReadOnly) && file.readAll().contains("2024-02-29,09:00,18:00"));
        QTimer::singleShot(0, &window, [&]() { window.findChild<QFileDialog*>()->reject(); });
        button->click();
        expectTrue("cancel returns to main window", !QApplication::activeModalWidget());
    }

    void testForecastRefresh()
    {
        QSettings storage;
        storage.clear();
        const QDate today = QDate::currentDate();
        const QDate other(today.year(), today.month(), today.day() == 1 ? 2 : 1);
        AttendanceRecord shift;
        shift.state = RecordState::Pending;
        shift.departureTime = { };
        expectTrue("seed pending forecast", AttendanceSettings::saveRecord(storage, today, shift));
        AttendanceMainWindow window;
        auto* panel = window.findChild<TodayAttendancePanel*>();
        auto* projection = panel->findChild<QLabel*>(u"todayProjection"_s);
        auto* timer = panel->findChild<QTimer*>(u"shiftClock"_s);
        const auto initial = projection->text();
        expectTrue("initial monthly forecast", initial.contains(u"月均达标 21:00"));
        storage.setValue(other.toString(Qt::ISODate) + u"/activeSlot", 0);
        QMetaObject::invokeMethod(timer, "timeout");
        window.findChild<CustomCalendarWidget*>()->showNextMonth();
        QApplication::processEvents();
        expectTrue("clock and navigation reuse projection", projection->text() == initial);
        panel->recordChanged();
        expectTrue("record changes invalidate projection", projection->text().contains(u"月均达标 数据不全"));
        TimeSettingDialog editor(today);
        auto* forecast = editor.findChild<QLabel*>(u"forecast"_s);
        expectTrue("pending editor also warns about incomplete month", forecast->text().contains(u"月均达标 数据不全"));
        expectTrue("remove damaged day", AttendanceSettings::removeRecord(storage, other));
        panel->recordChanged();
        expectTrue("repair restores monthly forecast", projection->text() == initial);
        window.findChild<QDoubleSpinBox*>(u"targetOvertimeHoursSpinBox"_s)->setValue(1.5);
        QApplication::processEvents();
        expectTrue("preview uses new target", projection->text().contains(u"月均达标 20:00"));
    }

    void testIndependentPunches()
    {
        QSettings settings;
        settings.clear();
        const auto today = QDate::currentDate();
        const auto yesterday = today.addDays(-1);
        WorkSchedule previous;
        previous.mealSubsidyTime = QTime(20, 15);
        expectTrue("seed yesterday pending",
                   AttendanceSettings::punchIn(settings, { yesterday, QTime(23, 59) }, previous));
        const auto icon = qApp->windowIcon();
        qApp->setWindowIcon(QIcon(u":/Icons/logo.ico"_s));
        AttendanceMainWindow window;
        qApp->setWindowIcon(icon);
        window.resize(720, 520);
        window.show();
        QApplication::processEvents();
        auto* start = window.findChild<QPushButton*>(u"punchIn"_s);
        auto* finishYesterday = window.findChild<QPushButton*>(u"punchOutYesterday"_s);
        auto* forecast = window.findChild<QLabel*>(u"todayProjection"_s);
        expectTrue("independent punch controls exist", start && finishYesterday && forecast);
        if (!start || !finishYesterday || !forecast) {
            return;
        }
        QAction* trayYesterday = nullptr;
        if (QSystemTrayIcon::isSystemTrayAvailable()) {
            auto* tray = window.findChild<QSystemTrayIcon*>();
            if (tray && tray->contextMenu()) {
                for (auto* action : tray->contextMenu()->actions()) {
                    if (action->text() == finishYesterday->text()) {
                        trayYesterday = action;
                    }
                }
            }
            expectTrue("tray offers yesterday separately",
                       trayYesterday && trayYesterday->isVisible() && trayYesterday->isEnabled());
        }
        expectTrue("yesterday can finish without replacing today",
                   finishYesterday->isVisible() && finishYesterday->isEnabled() && start->isEnabled());
        expectTrue("overnight forecast uses saved schedule",
                   forecast->text().contains(u"昨日班次") && forecast->text().contains(u"20:15"));
        expectTrue("today can start before yesterday closes", clickWithoutUnexpectedMessageBox(*start));
        const auto open = AttendanceSettings::loadRecord(QSettings { }, yesterday, { });
        expectTrue("today start leaves yesterday open", open && open->state == RecordState::Pending);
        expectTrue("today takes forecast priority",
                   forecast->text().contains(u"今日班次") && forecast->text().contains(u"21:00"));
        QApplication::processEvents();
        auto* pendingCount = window.findChild<QLabel*>(u"pendingCount"_s);
        expectTrue("pending count visible at minimum size", pendingCount && !pendingCount->visibleRegion().isEmpty());
        expectTrue("two shifts fit small window", window.size() == QSize(720, 520) && finishYesterday->isVisible());
        auto* calendar = window.findChild<CustomCalendarWidget*>();
        auto* table = calendar->findChild<QTableView*>();
        const QDate sample(2024, 4, 1);
        auto record = AttendanceSettings::createRecord(sample, { });
        record.arrivalTime = QTime(8, 15);
        record.departureTime = QTime(18, 45);
        expectTrue("seed compact display", AttendanceSettings::saveRecord(settings, sample, record));
        calendar->setCurrentPage(2024, 4);
        QApplication::processEvents();
        auto cell = table->visualRect(table->model()->index(2, 0));
        cell.setTop(cell.center().y());
        const auto punchImage = table->viewport()->grab(cell).toImage();
        window.findChild<QPushButton*>(u"hoursView"_s)->click();
        expectTrue("compact modes paint distinct details below the date",
                   punchImage != table->viewport()->grab(cell).toImage());
        expectTrue("finish yesterday separately", clickWithoutUnexpectedMessageBox(*finishYesterday));
        const auto closed = AttendanceSettings::loadRecord(QSettings { }, yesterday, { });
        const auto current = AttendanceSettings::loadRecord(QSettings { }, today, { });
        expectTrue("only yesterday closes",
                   closed && closed->state == RecordState::Complete && closed->nextDay && current &&
                       current->state == RecordState::Pending);
        expectTrue("yesterday action removed after finish", finishYesterday->isHidden() && !start->isEnabled());
        expectTrue("tray removes completed yesterday", !trayYesterday || !trayYesterday->isVisible());
        settings.clear();
    }

    void testClearDeparture()
    {
        QSettings store;
        store.clear();
        const QDate date(2026, 6, 4);
        auto original = AttendanceSettings::createRecord(date, { });
        original.nextDay = true;
        original.departureTime = QTime(1, 35);
        expectTrue("seed overnight record", AttendanceSettings::saveRecord(store, date, original));
        TimeSettingDialog editor(date);
        editor.show();
        editor.findChild<QComboBox*>(u"recordState"_s)->setCurrentIndex(static_cast<int>(RecordState::Pending));
        for (bool accept : { false, true }) {
            bool prompted = false;
            QTimer::singleShot(0, &editor, [&]() {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) {
                    return;
                }
                prompted = box->text().contains(u"次日 01:35") && box->defaultButton() == box->escapeButton();
                for (auto* button : box->buttons()) {
                    if (box->buttonRole(button) == (accept ? QMessageBox::DestructiveRole : QMessageBox::RejectRole)) {
                        button->click();
                        return;
                    }
                }
                box->reject();
            });
            editor.findChild<QPushButton*>(u"primaryButton"_s)->click();
            QApplication::processEvents();
            expectTrue("explicit confirmation with original departure", prompted);
            const auto saved = AttendanceSettings::loadRecord(QSettings { }, date, { });
            if (accept) {
                expectTrue("confirmed pending persists",
                           saved && saved->state == RecordState::Pending && !saved->nextDay &&
                               !saved->departureTime.isValid() && !editor.isVisible());
            }
            else {
                expectTrue("cancel keeps overnight departure",
                           saved && saved->nextDay && saved->departureTime == original.departureTime &&
                               editor.isVisible());
            }
        }
        store.clear();
    }

    void testLeaveRoundTrip()
    {
        QSettings settings;
        settings.clear();
        const QDate date(2026, 6, 1);
        expectTrue("seed draft before leave", AttendanceSettings::punchIn(settings, { date, QTime(9, 13) }, { }));
        TimeSettingDialog dialog(date);
        dialog.show();
        auto* type = dialog.findChild<QComboBox*>(u"dayType"_s);
        auto* mode = dialog.findChild<QComboBox*>(u"recordState"_s);
        auto* departure = dialog.findChild<QTimeEdit*>(u"departureEdit"_s);
        auto* save = dialog.findChild<QPushButton*>(u"primaryButton"_s);
        expectTrue("leave controls exist", type && mode && departure && save);
        if (!type || !mode || !departure || !save) {
            return;
        }
        type->setCurrentIndex(static_cast<int>(DayType::Leave));
        expectTrue("leave forces marker", !mode->isEnabled() && dialog.record().state == RecordState::Marker);
        type->setCurrentIndex(static_cast<int>(DayType::Automatic));
        expectTrue("undo leave restores pending mode",
                   mode->isEnabled() && !departure->isEnabled() && dialog.record().state == RecordState::Pending);
        expectTrue("save restored draft", clickWithoutUnexpectedMessageBox(*save));
        const auto draft = AttendanceSettings::loadRecord(QSettings { }, date, { });
        expectTrue("undo leave never invents departure",
                   draft && draft->state == RecordState::Pending && draft->arrivalTime == QTime(9, 13) &&
                       !draft->departureTime.isValid());
        TimeSettingDialog custom(date.addDays(1));
        auto* customType = custom.findChild<QComboBox*>(u"dayType"_s);
        customType->setCurrentIndex(static_cast<int>(DayType::Holiday));
        custom.findChild<QComboBox*>(u"recordState"_s)->setCurrentIndex(static_cast<int>(RecordState::Complete));
        custom.findChild<QCheckBox*>(u"allWorkIsOvertimeCheckBox"_s)->setChecked(false);
        customType->setCurrentIndex(static_cast<int>(DayType::Leave));
        customType->setCurrentIndex(static_cast<int>(DayType::Holiday));
        expectTrue("undo leave preserves unsaved holiday options",
                   custom.record().state == RecordState::Complete && !custom.record().allWorkIsOvertime);
        settings.clear();
    }

    void testTodayAndReports()
    {
        QSettings settings;
        settings.clear();
        const auto today = QDate::currentDate();
        {
            AttendanceMainWindow window;
            window.resize(720, 520);
            window.show();
            QApplication::processEvents();
            auto* status = window.findChild<QLabel*>(u"todayStatus"_s);
            auto* details = window.findChild<QLabel*>(u"todayShiftDetails"_s);
            expectTrue("unpunched status", status && status->text() == u"未打卡");
            auto* start = window.findChild<QPushButton*>(u"punchIn"_s);
            expectTrue("one click starts shift",
                       start && start->isEnabled() && clickWithoutUnexpectedMessageBox(*start));
            const auto draft = AttendanceSettings::loadRecord(settings, today, { });
            expectTrue("draft saved without departure",
                       draft && draft->state == RecordState::Pending && !start->isEnabled());
            expectTrue("pending status shows arrival",
                       status && status->text() == u"待下班" && details && draft &&
                           details->text().contains(draft->arrivalTime.toString(u"HH:mm"_s)));
            auto* forecast = window.findChild<QLabel*>(u"todayProjection"_s);
            expectTrue("live projection", forecast && forecast->text().contains(u"餐补 21:00"));
            expectTrue("draft not counted",
                       window.findChild<QLabel*>(u"statsWorkDaysValueLabel"_s)->text() == u"0 / 0 天");
            auto* hours = window.findChild<QPushButton*>(u"hoursView"_s);
            auto* punches = window.findChild<QPushButton*>(u"punchView"_s);
            expectTrue("punch mode by default", punches->isChecked() && !hours->isChecked());
            hours->click();
            hours->click();
            expectTrue("hours mode exclusive", hours->isChecked() && !punches->isChecked());
            expectTrue("show only the next punch action",
                       start->isHidden() && window.findChild<QPushButton*>(u"punchOut"_s)->isVisible());
            expectTrue("small window with forecast", window.width() == 720 && window.height() == 520);
        }
        {
            TimeSettingDialog dialog(today);
            auto* mode = dialog.findChild<QComboBox*>(u"recordState"_s);
            expectTrue("draft reopens", mode && mode->currentIndex() == 1);
            if (!mode) {
                return;
            }
            mode->setCurrentIndex(0);
            dialog.findChild<QTimeEdit*>(u"arrivalEdit"_s)->setTime(QTime(9, 0));
            dialog.findChild<QCheckBox*>(u"nextDay"_s)->click();
            dialog.findChild<QTimeEdit*>(u"departureEdit"_s)->setTime(QTime(1, 0));
            expectTrue("overnight preview",
                       dialog.findChild<QLabel*>(u"actualWorkValueLabel"_s)->text() == u"14小时30分钟");
            expectTrue("manual finish",
                       clickWithoutUnexpectedMessageBox(*dialog.findChild<QPushButton*>(u"primaryButton"_s)));
        }
        const auto closed = AttendanceSettings::loadRecord(settings, today, { });
        expectTrue("manual finish persists", closed && closed->nextDay && closed->state == RecordState::Complete);
        const QDate first(2024, 2, 1);
        TimeSettingDialog leave(first);
        leave.findChild<QComboBox*>(u"dayType"_s)->setCurrentIndex(static_cast<int>(DayType::Leave));
        expectTrue("leave marker save",
                   clickWithoutUnexpectedMessageBox(*leave.findChild<QPushButton*>(u"primaryButton"_s)));
        const auto marker = AttendanceSettings::loadRecord(settings, first, { });
        expectTrue("leave has no punches",
                   marker && marker->state == RecordState::Marker && !marker->arrivalTime.isValid());
        AttendanceMainWindow window;
        window.show();
        auto* calendar = window.findChild<CustomCalendarWidget*>();
        calendar->setCurrentPage(2024, 2);
        QApplication::processEvents();
        auto* date = window.findChild<QLabel*>(u"todayDate"_s);
        auto* status = window.findChild<QLabel*>(u"todayStatus"_s);
        auto* details = window.findChild<QLabel*>(u"todayShiftDetails"_s);
        expectTrue("today stays distinct from the browsed month",
                   date && date->text().contains(today.toString(u"M月d日"_s)) && status &&
                       status->text() == u"已下班" && details && details->text().contains(u"次日 01:00"));
        auto* total = window.findChild<QLabel*>(u"targetTotal"_s);
        auto* percent = window.findChild<QLabel*>(u"targetPercent"_s);
        expectTrue("no eligible days explains hidden progress",
                   total && total->text().contains(u"暂无计入目标") && percent && !percent->isVisible());
        auto* batch = window.findChild<QPushButton*>(u"batchEdit"_s);
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) {
                return;
            }
            QTimer::singleShot(0, dialog, [&]() {
                auto* confirm = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                expectTrue("preview skips leave and weekends", confirm && confirm->text().contains(u"20 天"));
                if (confirm && confirm->button(QMessageBox::Yes)) {
                    confirm->button(QMessageBox::Yes)->click();
                }
            });
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            dialog->close();
        });
        batch->click();
        expectTrue("batch fills 20 remaining weekdays",
                   window.findChild<QLabel*>(u"statsWorkDaysValueLabel"_s)->text() == u"20 / 20 天");
        expectTrue("weekend skipped", !AttendanceSettings::hasRecord(settings, first.addDays(2)));
        QApplication::processEvents();
        auto* progress = window.findChild<QProgressBar*>(u"targetProgress"_s);
        expectTrue("target spans both columns",
                   progress->isVisible() &&
                       progress->width() == progress->parentWidget()->layout()->contentsRect().width());
        expectTrue("target hours and progress visible without hovering",
                   total && total->isVisible() && total->text() == u"目标 50小时" && percent && percent->isVisible() &&
                       percent->text() == u"0%");
        for (const auto scheme : { Qt::ColorScheme::Light, Qt::ColorScheme::Dark }) {
            AttendanceTheme::apply(*qApp, scheme);
            QApplication::processEvents();
            const auto color = calendar->dateTextFormat(first.addDays(1)).background().color();
            expectTrue("existing cells follow theme change",
                       color ==
                           AttendanceTheme::attendanceBackground(qApp->palette(), AttendanceTheme::DayTone::Normal));
        }
        AttendanceRecord extra;
        extra.departureTime = QTime(21, 0);
        expectTrue("seed annual overtime", AttendanceSettings::saveRecord(settings, QDate(2024, 3, 4), extra));
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            expectTrue("annual dialog opens", dialog != nullptr);
            if (!dialog) {
                return;
            }
            auto* table = dialog->findChild<QTableWidget*>(u"annualTable"_s);
            expectTrue("annual has monthly hours",
                       table && table->rowCount() == 12 && table->item(1, 2)->text() == u"160小时");
            const auto trend = [table](int row, int column) {
                return table->cellWidget(row, column)->findChild<QProgressBar*>();
            };
            expectTrue("annual trends scale independently",
                       trend(1, 6)->maximum() == 160 * 60 && trend(1, 6)->value() == 160 * 60 &&
                           trend(1, 7)->value() == 0 && trend(2, 7)->maximum() == 150 && trend(2, 7)->value() == 150);
            auto* year = dialog->findChild<QSpinBox*>(u"annualYear"_s);
            year->setValue(2001);
            expectTrue("empty year has no stale trends",
                       table->item(1, 2)->text() == u"—" && trend(1, 6)->value() == 0 && trend(2, 7)->value() == 0 &&
                           trend(2, 7)->maximum() > 0);
            year->setValue(2024);
            expectTrue("annual trends restore after year switch", trend(2, 7)->value() == 150);
            dialog->accept();
        });
        window.findChild<QPushButton*>(u"annualReport"_s)->click();
        settings.clear();
    }

    void testTimeRangeFeedback()
    {
        QSettings().clear();
        TimeSettingDialog editor(QDate(2026, 6, 6));
        editor.resize(420, 400);
        editor.show();
        QApplication::processEvents();
        auto* arrival = editor.findChild<QTimeEdit*>(u"arrivalEdit"_s);
        auto* departure = editor.findChild<QTimeEdit*>(u"departureEdit"_s);
        auto* overnight = editor.findChild<QCheckBox*>(u"nextDay"_s);
        auto* save = editor.findChild<QPushButton*>(u"primaryButton"_s);
        auto* guidance = editor.findChild<QLabel*>(u"forecast"_s);
        expectTrue("paired time fields fit compact editor",
                   arrival->y() == departure->y() && departure->geometry().right() < overnight->geometry().left() &&
                       !overnight->visibleRegion().isEmpty());
        departure->setTime(QTime(1, 30));
        expectTrue("invalid range highlights both fields",
                   !save->isEnabled() && guidance->isHidden() && arrival->property("validationError").toBool() &&
                       departure->property("validationError").toBool());
        overnight->click();
        expectTrue("overnight correction restores preview",
                   save->isEnabled() && !guidance->isHidden() && !departure->property("validationError").toBool());
    }

    void testWeekendOption()
    {
        QSettings { }.clear();
        const QDate saturday(2024, 2, 3);
        for (int offset = 0; offset < 3; ++offset) {
            const QDate date = saturday.addDays(offset);
            TimeSettingDialog dialog(date);
            dialog.show();
            QApplication::processEvents();
            auto* option = dialog.findChild<QCheckBox*>(u"allWorkIsOvertimeCheckBox"_s);
            expectTrue("option visible on Saturday and Sunday", option && option->isVisible() == (offset < 2));
            if (offset == 2 || !option) {
                continue;
            }
            expectFalse("weekend option off by default", option->isChecked());
            option->click();
            const auto* standard = dialog.findChild<QLabel*>(u"standardWorkValueLabel"_s);
            const auto* overtime = dialog.findChild<QLabel*>(u"overtimeValueLabel"_s);
            expectTrue("weekend preview",
                       standard && standard->text() == u"0分钟" && overtime && overtime->text() == u"8小时");
            expectFalse("weekend target stays unchecked", dialog.record().needAverageCal);
            dialog.findChild<QPushButton*>(u"primaryButton"_s)->click();
            TimeSettingDialog reopened(date);
            expectTrue("weekend option reopens checked", reopened.record().allWorkIsOvertime);
        }
    }
} // namespace

int main(int argc, char* argv[])
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication application(argc, argv);
    application.setStyle(u"Fusion"_s);
    application.setFont(QFont(u"Microsoft YaHei"_s, 9));
    AttendanceTheme::apply(application, Qt::ColorScheme::Light);
    QTemporaryDir settingsDirectory;
    if (!settingsDirectory.isValid()) {
        std::cerr << "failed to create temporary settings directory\n";
        return 1;
    }

    QCoreApplication::setOrganizationName(u"AttendanceAppTests"_s);
    QCoreApplication::setApplicationName(u"ApplicationUiTests"_s);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());

    testMainWindowStructure();
    testCalendarNavigation();
    testCalendarCellPresentation();
    testCalendarPresentationSnapshot();
    testRecordActions();
    testSettingsPreviewAndRecovery();
    testPendingScheduleSnapshot();
    testCorruptRecordDialog();
    testIncompleteMonth();
    testExportMonthlyCsv();
    testTimeRangeFeedback();
    testWeekendOption();
    testForecastRefresh();
    testIndependentPunches();
    testClearDeparture();
    testLeaveRoundTrip();
    testTodayAndReports();

    return failures == 0 ? 0 : 1;
}
