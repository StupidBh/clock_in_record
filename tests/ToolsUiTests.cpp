#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Settings/AttendanceBackup.h"
#include "Settings/TimeSettingDialog.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Widgets/AnomalyDialog.h"
#include <QFileDialog>
#include <QListWidget>
#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimeEdit>

using namespace UiTest;
using namespace AttendanceSettings;

namespace {
    void testPersonalPlan()
    {
        QSettings store;
        store.clear();
        AttendanceMainWindow window;
        window.resize(720, 520);
        window.show();
        QTimer::singleShot(0, &window, []() {
            auto* dialog = QApplication::activeModalWidget();
            dialog->resize(510, 380);
            dialog->findChild<QLineEdit*>(u"templateName"_s)->setText(u"早班"_s);
            dialog->findChild<QPushButton*>(u"addTemplate"_s)->click();
            dialog->findChild<QTimeEdit*>(u"templateTime0"_s)->setTime(QTime(8, 0));
            auto* tabs = dialog->findChild<QTabWidget*>();
            tabs->setCurrentIndex(1);
            auto* ledger = tabs->currentWidget();
            auto* reason = ledger->findChild<QLineEdit*>(u"reason"_s);
            reason->setText(u"期初"_s);
            ledger->findChild<QPushButton*>(u"addEntry"_s)->click();
            ledger->findChild<QComboBox*>()->setCurrentIndex(1);
            ledger->findChild<QSpinBox*>()->setValue(15);
            reason->setText(u"调休"_s);
            ledger->findChild<QPushButton*>(u"addEntry"_s)->click();
            expectTrue("balance", ledger->findChild<QLabel*>(u"balance"_s)->text().contains(u"45分钟"));
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        window.findChild<QAction*>(u"personalPlan"_s)->trigger();
        auto settings = loadGlobalSettings(QSettings { });
        expectTrue("plan persists without changing default",
                   settings.plan.ledger.size() == 2 && settings.schedule.workStartTime == QTime(9, 0) &&
                       settings.plan.templates.value(u"早班"_s).workStartTime == QTime(8, 0));
        const QDate date(2026, 6, 1);
        TimeSettingDialog editor(date);
        editor.show();
        auto* selector = editor.findChild<QComboBox*>(u"dayTemplate"_s);
        if (!selector) {
            expectTrue("template selector", false);
            return;
        }
        selector->setCurrentIndex(1);
        editor.findChild<QPushButton*>(u"primaryButton"_s)->click();
        QTemporaryDir dir;
        const auto path = dir.filePath(u"plan.json"_s);
        const auto backup = AttendanceBackup::capture(store);
        expectTrue("backup includes ledger and templates",
                   backup && AttendanceBackup::write(path, *backup) && AttendanceBackup::read(path) == *backup);
        settings.plan = { };
        expectTrue("clear plan", saveGlobalSettings(store, settings));
        const auto day = loadRecord(QSettings { }, date, { });
        expectTrue("template snapshot", day && day->schedule.workStartTime == QTime(8, 0));
        const int active = store.value(u"settings/activeSlot"_s).toInt();
        store.setValue(u"settings/slots/%1/plan"_s.arg(active), u"broken"_s);
        store.sync();
        const auto fallback = loadGlobalSettings(QSettings { });
        expectTrue("recover previous plan", fallback.requiresRepair && fallback.plan.ledger.size() == 2);
        store.clear();
    }

    void testReviewAndImport()
    {
        QSettings store;
        store.clear();
        const QDate first(2024, 6, 1);
        const QByteArray json = R"([{"date":"2024-06-01","type":"workday"},{"date":"2024-06-03","type":"holiday"}])";
        const auto calendar = BatchAttendance::parseCalendar(json);
        expectTrue("valid calendar", calendar && calendar->size() == 2);
        auto invalid = json;
        invalid.replace("2024-06-03", "2024-06-01");
        expectFalse("duplicate date", BatchAttendance::parseCalendar(invalid).has_value());
        invalid.replace("2024-06-01", "2024-06-31");
        expectFalse("invalid date", BatchAttendance::parseCalendar(invalid).has_value());
        QTemporaryDir dir;
        QFile file(dir.filePath(u"calendar.json"_s));
        expectTrue("write calendar", file.open(QIODevice::WriteOnly) && file.write(json) == json.size());
        file.close();
        AttendanceMainWindow window;
        window.resize(720, 520);
        window.show();
        window.findChild<CustomCalendarWidget*>()->setCurrentPage(2024, 6);
        QApplication::processEvents();
        QTimer::singleShot(0, &window, [&]() {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            picker->selectFile(file.fileName());
            QMetaObject::invokeMethod(picker, "accept");
            QTimer::singleShot(0, &window, [&]() {
                auto* preview = QApplication::activeModalWidget();
                QTimer::singleShot(0, preview, []() {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    expectTrue("preview entries", box->detailedText().contains(u"2024-06-03"));
                    box->button(QMessageBox::Yes)->click();
                });
                preview->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
        });
        window.findChild<QAction*>(u"importCalendar"_s)->trigger();
        const auto data = loadMonth(store, first, { });
        const auto issues = AnomalyDialog::issues(data, first, first.addDays(3));
        expectTrue("only adjusted Saturday missing", issues.size() == 1 && issues.contains(first));
        expectTrue("start cutoff", AnomalyDialog::issues(data, first.addDays(1), first.addDays(3)).isEmpty());
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = QApplication::activeModalWidget();
            auto* list = dialog->findChild<QListWidget*>(u"issueList"_s);
            const auto count = list->count();
            expectTrue("adjusted workday first", count && list->item(0)->text().contains(u"2024-06-01"));
            QTimer::singleShot(0, dialog, []() {
                auto* editor = QApplication::activeModalWidget();
                editor->findChild<QComboBox*>(u"recordState"_s)->setCurrentIndex(0);
                editor->findChild<QPushButton*>(u"primaryButton"_s)->click();
            });
            dialog->findChild<QPushButton*>(u"correctIssue"_s)->click();
            expectTrue("fixed date disappears", list->count() == count - 1);
            dialog->close();
        });
        window.findChild<QAction*>(u"anomalies"_s)->trigger();
        BatchAttendance::Calendar changes { { first, DayType::Rest }, { first.addDays(2), DayType::Rest } };
        expectTrue("skip existing dates", BatchAttendance::calendarPlan(changes, store, { }, false).isEmpty());
        const auto plan = BatchAttendance::calendarPlan(changes, store, { }, true);
        expectTrue("only replace marker", plan.size() == 1 && !plan.contains(first));
        BatchAttendance history;
        expectTrue("undo imported change", history.apply(store, plan).written == 1 && history.undo(store).written == 1);
        store.clear();
    }

    void testPlanning()
    {
        QSettings store;
        store.clear();
        AttendanceMainWindow window;
        window.show();
        const auto before = AttendanceBackup::capture(store);
        QTimer::singleShot(0, &window, []() {
            auto* dialog = QApplication::activeModalWidget();
            dialog->resize(500, 360);
            dialog->findChild<QSpinBox*>(u"trialTarget"_s)->setValue(60);
            expectTrue("plan shown", !dialog->findChild<QLabel*>(u"planSummary"_s)->text().isEmpty());
            dialog->findChild<QTabWidget*>()->setCurrentIndex(1);
            dialog->findChild<QTimeEdit*>(u"trialDeparture"_s)->setTime(QTime(20, 30));
            auto* table = dialog->findChild<QTableWidget*>(u"scenarios"_s);
            expectTrue("meal threshold",
                       table->rowCount() == 4 && table->item(0, 3)->text() == u"否" &&
                           table->item(1, 3)->text() == u"是");
            dialog->close();
        });
        window.findChild<QAction*>(u"planning"_s)->trigger();
        expectTrue("projections never write", before && AttendanceBackup::capture(store) == *before);
    }

    void testSearch()
    {
        QSettings store;
        store.clear();
        const auto date = QDate::currentDate();
        AttendanceRecord record;
        record.details.note = u"周会"_s;
        record.details.tags = { u"Project"_s };
        expectTrue("seed search", saveRecord(store, date, record));
        AttendanceMainWindow window;
        window.show();
        QTimer::singleShot(0, &window, [] {
            auto* dialog = QApplication::activeModalWidget();
            auto* table = dialog->findChild<QTableWidget*>();
            auto* keyword = dialog->findChild<QLineEdit*>(u"searchText"_s);
            keyword->setText(u"project"_s);
            expectTrue("case insensitive tag match", table->rowCount() == 1);
            keyword->setText(u"不存在"_s);
            expectTrue("filters out irrelevant records", table->rowCount() == 0);
            keyword->setText(u"周会"_s);
            expectTrue("notes searchable", table->rowCount() == 1);
            dialog->close();
        });
        window.findChild<QAction*>(u"searchRecords"_s)->trigger();
        store.clear();
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"ToolsUiTests"_s,
               { testPersonalPlan, testReviewAndImport, testPlanning, testSearch });
}
