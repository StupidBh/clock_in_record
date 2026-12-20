#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Application/Theme.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/TimeSettingDialog.h"
#include "Widgets/TodayAttendancePanel.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QMenu>
#include <QPushButton>
#include <QProgressBar>
#include <QSettings>
#include <QSpinBox>
#include <QSystemTrayIcon>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimeEdit>
#include <QTimer>

using namespace UiTest;

namespace {
    void testIncompleteMonth()
    {
        QSettings settings;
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
        expectFalse("corrupt date is not blank", calendar->dateTextFormat(first).isEmpty());
        calendar->showNextMonth();
        QApplication::processEvents();
        expectTrue("other month has no warning", warning && warning->isHidden());
    }

    void testExportMonthlyCsv()
    {
        QTemporaryDir directory;
        QSettings settings;
        const QDate day(2024, 2, 29);
        AttendanceRecord record;
        record.details.note = u"客户项目"_s;
        record.details.tags = { u"private"_s };
        record.details.leave = { { 540, 565 } };
        expectTrue("seed export month", AttendanceSettings::saveRecord(settings, day, record));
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
                expectTrue("monthly export defaults to redaction", dialog->selectedNameFilter().startsWith(u"脱敏"));
                dialog->selectFile(path);
                QMetaObject::invokeMethod(dialog, "accept");
            }
        });
        button->click();
        QFile file(path);
        expectTrue("export saved to selected path", file.open(QIODevice::ReadOnly));
        const auto redacted = file.readAll();
        expectTrue("redacted CSV retains punches but no details",
                   redacted.contains("2024-02-29,09:00,18:00") && !redacted.contains(record.details.note.toUtf8()) &&
                       !redacted.contains("private") && !redacted.contains("09:25"));
        const auto fullPath = directory.filePath(u"完整.csv"_s);
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QFileDialog*>();
            dialog->selectNameFilter(dialog->nameFilters().last());
            dialog->selectFile(fullPath);
            QMetaObject::invokeMethod(dialog, "accept");
        });
        button->click();
        QFile detailed(fullPath);
        expectTrue("explicit full export", detailed.open(QIODevice::ReadOnly));
        const auto full = detailed.readAll();
        expectTrue("full CSV includes details",
                   full.contains(record.details.note.toUtf8()) && full.contains("private") && full.contains("09:25"));
        QTimer::singleShot(0, &window, [&]() { window.findChild<QFileDialog*>()->reject(); });
        button->click();
        expectTrue("cancel returns to main window", !QApplication::activeModalWidget());
    }

    void testForecastRefresh()
    {
        QSettings storage;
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
        expectTrue("countdown and planning shortcuts",
                   !panel->findChild<QLabel*>(u"departureCountdown"_s)->text().isEmpty() &&
                       !window.findChild<QLabel*>(u"monthOutlook"_s)->text().isEmpty() &&
                       window.findChild<QPushButton*>(u"reviewMonth"_s) &&
                       window.findChild<QPushButton*>(u"planMonth"_s));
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
        // Make the overlap independent of whether the clock crosses a minute during the test.
        auto draft = AttendanceSettings::loadRecord(settings, today, { }).value();
        draft.arrivalTime = QTime(0, 0);
        expectTrue("seed early shift", AttendanceSettings::saveRecord(settings, today, draft));
        window.findChild<TodayAttendancePanel*>()->recordChanged();
        bool prompted = false;
        QTimer guard;
        guard.setSingleShot(true);
        QObject::connect(&guard, &QTimer::timeout, &window, [&]() {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box) {
                prompted = box->text().contains(u"班次重叠") && box->text().contains(u"00:00") &&
                           box->defaultButton() == box->button(QMessageBox::Cancel);
                if (prompted) {
                    box->button(QMessageBox::Yes)->click();
                }
                else {
                    box->reject();
                }
            }
        });
        guard.start(100);
        finishYesterday->click();
        guard.stop();
        const auto closed = AttendanceSettings::loadRecord(QSettings { }, yesterday, { });
        const auto current = AttendanceSettings::loadRecord(QSettings { }, today, { });
        expectTrue("yesterday checks today's pending shift except at midnight",
                   closed && prompted == (closed->departureTime > draft.arrivalTime));
        expectTrue("only yesterday closes",
                   closed && closed->state == RecordState::Complete && closed->nextDay && current &&
                       current->state == RecordState::Pending);
        expectTrue("yesterday action removed after finish", finishYesterday->isHidden() && !start->isEnabled());
        expectTrue("tray removes completed yesterday", !trayYesterday || !trayYesterday->isVisible());
    }

    void testTrayReminders()
    {
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            return;
        }
        QSettings store;
        const auto icon = qApp->windowIcon();
        qApp->setWindowIcon(QIcon(u":/Icons/logo.ico"_s));
        AttendanceMainWindow window;
        qApp->setWindowIcon(icon);
        auto* tray = window.findChild<QSystemTrayIcon*>();
        QAction* reminders = nullptr;
        if (tray && tray->contextMenu()) {
            for (auto* action : tray->contextMenu()->actions()) {
                if (action->isCheckable()) {
                    reminders = action;
                }
            }
        }
        expectTrue("reminders default to off", reminders && !reminders->isChecked());
        if (!reminders) {
            return;
        }
        reminders->trigger();
        expectTrue("tray saves enabled state", AttendanceSettings::remindersEnabled(QSettings { }));
        store.setValue(u"metadata/storageVersion"_s, AttendanceSettings::CurrentStorageVersion + 1);
        bool warned = false;
        QTimer::singleShot(0, &window, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                warned = box->text().contains(u"未能保存");
                box->accept();
            }
        });
        reminders->trigger();
        QApplication::processEvents();
        expectTrue("failed save warns and restores the toggle",
                   warned && reminders->isChecked() && AttendanceSettings::remindersEnabled(QSettings { }));
    }

    void testTodayShift()
    {
        QSettings settings;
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
        AttendanceMainWindow window;
        window.show();
        auto* calendar = window.findChild<CustomCalendarWidget*>();
        calendar->showPreviousMonth();
        QApplication::processEvents();
        auto* date = window.findChild<QLabel*>(u"todayDate"_s);
        auto* status = window.findChild<QLabel*>(u"todayStatus"_s);
        auto* details = window.findChild<QLabel*>(u"todayShiftDetails"_s);
        expectTrue("today stays distinct from the browsed month",
                   date && date->text().contains(today.toString(u"M月d日"_s)) && status &&
                       status->text() == u"已下班" && details && details->text().contains(u"次日 01:00"));
    }

    void testTargetProgress()
    {
        QSettings settings;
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
        auto* total = window.findChild<QLabel*>(u"targetTotal"_s);
        auto* percent = window.findChild<QLabel*>(u"targetPercent"_s);
        expectTrue("leave alone does not create a target",
                   total && total->text().contains(u"暂无计入目标") && percent && !percent->isVisible());
        expectTrue("add eligible day", AttendanceSettings::saveRecord(settings, first.addDays(1), { }));
        window.findChild<TodayAttendancePanel*>()->recordChanged();
        QApplication::processEvents();
        auto* progress = window.findChild<QProgressBar*>(u"targetProgress"_s);
        expectTrue("target spans both columns",
                   progress->isVisible() &&
                       progress->width() == progress->parentWidget()->layout()->contentsRect().width());
        expectTrue("target hours and progress visible without hovering",
                   total && total->isVisible() && total->text() == u"目标 2小时30分钟" && percent &&
                       percent->isVisible() && percent->text() == u"0%");
        for (const auto scheme : { Qt::ColorScheme::Dark, Qt::ColorScheme::Light }) {
            AttendanceTheme::apply(*qApp, scheme);
            QApplication::processEvents();
            const auto color = calendar->dateTextFormat(first.addDays(1)).background().color();
            expectTrue("existing cells follow theme change",
                       color ==
                           AttendanceTheme::attendanceBackground(qApp->palette(), AttendanceTheme::DayTone::Normal));
        }
    }

    void testAnnualReport()
    {
        QSettings settings;
        expectTrue("seed February",
                   AttendanceSettings::saveRecord(settings, QDate(2024, 2, 1), { }) &&
                       AttendanceSettings::saveRecord(settings, QDate(2024, 2, 29), { }));
        AttendanceRecord extra;
        extra.departureTime = QTime(21, 0);
        expectTrue("seed annual overtime", AttendanceSettings::saveRecord(settings, QDate(2024, 3, 4), extra));
        extra.departureTime = QTime(19, 30);
        expectTrue("seed prior year", AttendanceSettings::saveRecord(settings, QDate(2023, 3, 1), extra));
        AttendanceMainWindow window;
        window.findChild<CustomCalendarWidget*>()->setCurrentPage(2024, 2);
        window.show();
        QApplication::processEvents();
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            expectTrue("annual dialog opens", dialog != nullptr);
            if (!dialog) {
                return;
            }
            auto* table = dialog->findChild<QTableWidget*>(u"annualTable"_s);
            expectTrue("annual has monthly hours",
                       table && table->rowCount() == 12 && table->item(1, 2)->text() == u"16小时");
            const auto trend = [table](const int row, const int column) {
                return table->cellWidget(row, column)->findChild<QProgressBar*>();
            };
            expectTrue("annual trends scale independently",
                       trend(1, 6)->maximum() == 16 * 60 && trend(1, 6)->value() == 16 * 60 &&
                           trend(1, 7)->value() == 0 && trend(2, 7)->maximum() == 150 && trend(2, 7)->value() == 150);
            auto* year = dialog->findChild<QSpinBox*>(u"annualYear"_s);
            year->setValue(2001);
            expectTrue("empty year has no stale trends",
                       table->item(1, 2)->text() == u"—" && trend(1, 6)->value() == 0 && trend(2, 7)->value() == 0 &&
                           trend(2, 7)->maximum() > 0);
            year->setValue(2024);
            expectTrue("annual trends restore after year switch", trend(2, 7)->value() == 150);
            QTimer::singleShot(0, dialog, [] {
                auto* d = QApplication::activeModalWidget();
                d->resize(570, 370);
                auto* mode = d->findChild<QComboBox*>(u"chartMode"_s);
                auto* summary = d->findChild<QLabel*>(u"chartSummary"_s);
                expectTrue("year comparison", mode->currentIndex() == 1 && summary->text().contains(u"2023"));
                mode->setCurrentIndex(2);
                auto* chart = d->findChild<QWidget*>(u"reportPlot"_s);
                const auto heat = chart->grab().toImage();
                expectTrue("heatmap covers leap year", summary->text().contains(u"366"));
                mode->setCurrentIndex(0);
                d->findChild<QComboBox*>(u"chartMonth"_s)->setCurrentIndex(1);
                expectTrue("month compares previous year and renders",
                           summary->text().contains(u"2023-02") && chart->grab().toImage() != heat);
                d->findChild<QComboBox*>(u"chartMonth"_s)->setCurrentIndex(0);
                d->findChild<QComboBox*>(u"chartBaseline"_s)->setCurrentIndex(1);
                expectTrue("January compares December", summary->text().contains(u"2023-12"));
                d->close();
            });
            dialog->findChild<QPushButton*>(u"yearCharts"_s)->click();
            QTimer::singleShot(0, dialog, []() {
                auto* compare = QApplication::activeModalWidget();
                compare->resize(530, 370);
                auto* period = compare->findChild<QComboBox*>(u"trendPeriod"_s);
                auto* grid = compare->findChild<QTableWidget*>(u"comparison"_s);
                expectTrue("monthly difference",
                           grid->rowCount() == 12 && grid->item(2, 3)->text() == u"+2小时30分钟" &&
                               grid->item(2, 5)->text() == u"+1小时30分钟");
                period->setCurrentIndex(1);
                expectTrue("quarterly difference",
                           grid->rowCount() == 4 && grid->item(0, 5)->text() == u"+1小时30分钟");
                period->setCurrentIndex(2);
                expectTrue("five annual periods", grid->rowCount() == 5 && grid->item(4, 0)->text() == u"2024");
                compare->findChild<QComboBox*>(u"trendMetric"_s)->setCurrentIndex(3);
                expectTrue("compare days", grid->item(4, 5)->text() == u"+2 天");
                compare->close();
            });
            dialog->findChild<QPushButton*>(u"comparePeriods"_s)->click();
            QTemporaryDir dir;
            const auto path = dir.filePath(u"annual.csv"_s);
            QTimer::singleShot(0, dialog, [&]() {
                auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                picker->selectFile(path);
                QMetaObject::invokeMethod(picker, "accept");
            });
            dialog->findChild<QPushButton*>(u"annualCsv"_s)->click();
            QFile file(path);
            expectTrue("open annual export", file.open(QIODevice::ReadOnly));
            const auto csv = file.readAll();
            expectTrue("monthly, quarterly and annual rows",
                       csv.startsWith("\xEF\xBB\xBF") && csv.count("\r\n") == 18 &&
                           csv.contains("2024-03,1,1,630,150,") && csv.contains("2024-Q1,3,3,1590,150,") &&
                           csv.contains(u"2024 全年,3,3,1590,150,"_s.toUtf8()));
            dialog->accept();
        });
        window.findChild<QPushButton*>(u"annualReport"_s)->click();
    }

    void testMonthlyRules()
    {
        using namespace AttendanceSettings;
        QSettings store;
        const auto today = QDate::currentDate();
        const QDate first(today.year(), today.month(), 1);
        const AttendanceRecord shortDay { .needAverageCal = false, .arrivalTime = QTime(10, 0) };
        const AttendanceRecord longDay { .needAverageCal = false, .departureTime = QTime(23, 0) };
        expectTrue("seed two excluded days",
                   saveGlobalSettings(store, { .overtimeOffsetsMissingWork = true }) &&
                       saveRecord(store, first, shortDay) && saveRecord(store, first.addDays(1), longDay));
        AttendanceMainWindow window;
        auto* total = window.findChild<QLabel*>(u"statsOvertimeValueLabel"_s);
        auto* missing = window.findChild<QLabel*>(u"statsMissingWorkValueLabel"_s);
        auto* target = window.findChild<QLabel*>(u"statsTargetValueLabel"_s);
        expectTrue("offset settles across dates even with no target days",
                   total->text() == u"3小时30分钟" && missing->text() == u"0分钟" &&
                       missing->property("tone").toString() == u"neutral" && target->text() == u"--");
        window.findChild<QCheckBox*>(u"overtimeOffsetsMissingWorkCheckBox"_s)->setChecked(false);
        QApplication::processEvents();
        expectTrue("rule preview restores raw totals and shortage warning",
                   total->text() == u"4小时30分钟" && missing->text() == u"1小时" &&
                       missing->property("tone").toString() == u"error" && target->text() == u"--");
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"ReportUiTests"_s,
               { testIncompleteMonth,
                 testMonthlyRules,
                 testExportMonthlyCsv,
                 testForecastRefresh,
                 testIndependentPunches,
                 testTrayReminders,
                 testTodayShift,
                 testTargetProgress,
                 testAnnualReport });
}
