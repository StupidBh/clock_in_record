#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Settings/AttendanceBackup.h"
#include "Settings/TimeSettingDialog.h"
#include "Calendar/CustomCalendarWidget.h"
#include <QFileDialog>
#include <QListWidget>
#include <QAction>
#include <QCheckBox>
#include <QDoubleSpinBox>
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
        settings.plan = { };
        expectTrue("clear plan", saveGlobalSettings(store, settings));
        const auto day = loadRecord(QSettings { }, date, { });
        expectTrue("template snapshot", day && day->schedule.workStartTime == QTime(8, 0));
    }

    void testWorkPolicies()
    {
        QSettings store;
        const QDate first(2024, 6, 1);
        GlobalSettings original;
        auto early = original.schedule;
        early.workStartTime = QTime(8, 0);
        original.plan.templates.insert(u"早班"_s, early);
        expectTrue("seed schedule template", saveGlobalSettings(store, original));
        store.setValue(u"metadata/storageVersion"_s, 4);
        store.sync();
        AttendanceMainWindow window;
        window.show();
        window.findChild<CustomCalendarWidget*>()->setCurrentPage(2024, 6);
        QApplication::processEvents();
        auto* action = window.findChild<QAction*>(u"workPolicies"_s);
        QTimer::singleShot(0, &window, [] {
            auto* dialog = QApplication::activeModalWidget();
            auto* tabs = dialog->findChild<QTabWidget*>();
            dialog->findChild<QCheckBox*>(u"cycleEnabled"_s)->setChecked(true);
            dialog->findChild<QSpinBox*>(u"cycleLength"_s)->setValue(2);
            dialog->findChild<QComboBox*>(u"cycleDay0"_s)->setCurrentIndex(2);
            dialog->findChild<QComboBox*>(u"cycleDay1"_s)->setCurrentIndex(0);
            tabs->setCurrentIndex(1);
            dialog->findChild<QCheckBox*>(u"payEnabled"_s)->setChecked(true);
            dialog->findChild<QDoubleSpinBox*>(u"hourlyRate"_s)->setValue(50.00);
            tabs->setCurrentIndex(2);
            dialog->findChild<QSpinBox*>(u"leaveQuota"_s)->setValue(960);
            dialog->findChild<QLineEdit*>(u"leaveReason"_s)->setText(u"年假"_s);
            dialog->findChild<QPushButton*>(u"useLeave"_s)->click();
            expectTrue("leave balance", dialog->findChild<QLabel*>(u"leaveBalance"_s)->text().contains(u"剩余 8小时"));
            if (!clickWithoutUnexpectedMessageBox(
                    *dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save))) {
                expectTrue("policy save", false);
                dialog->close();
            }
        });
        action->trigger();
        const auto settings = loadGlobalSettings(QSettings { });
        const auto& plan = settings.plan;
        const auto& cycle = plan.cycle;
        expectTrue("policy migration and roundtrip",
                   store.value(u"metadata/storageVersion"_s).toInt() == CurrentStorageVersion &&
                       !settings.requiresRepair && plan.templates == original.plan.templates &&
                       cycle.days.size() == 2 && cycle.first == first && cycle.last == QDate(2024, 12, 31) &&
                       plan.pay.hourlyCents == 5000 && plan.allowances.value(2024) == 960 &&
                       plan.usedLeave(2024) == 480 && !plan.usedLeave(2025));
        expectTrue("no automatic punches", loadRecord(store, first, { }) == std::unexpected(RecordReadError::Missing));
        const auto shift = TimeSettingDialog(first).record();
        expectTrue("weekend early shift",
                   shift.arrivalTime == QTime(8, 0) && shift.dayType == DayType::Workday && shift.needAverageCal);
    }

    void testReviewAndImport()
    {
        QSettings store;
        const QDate first(2024, 6, 1);
        const QByteArray json = R"([{"date":"2024-06-01","type":"workday"},{"date":"2024-06-03","type":"holiday"}])";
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
        const auto corrected = loadRecord(store, first, { });
        expectTrue("correction saved on adjusted Saturday",
                   corrected && corrected->state == RecordState::Complete && corrected->dayType == DayType::Workday);
    }

    void testPlanning()
    {
        QSettings store;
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
    }

    void testExternalCsv()
    {
        QSettings store;
        const QDate start(2024, 2, 29);
        expectTrue("protect pending day", punchIn(store, QDateTime(start.addDays(1), QTime(9, 0)), { }));
        QTemporaryDir dir;
        QFile file(dir.filePath(u"external.csv"_s));
        const QByteArray csv =
            QByteArray::fromHex("efbbbf") +
            u"日期,上班,下班,次日\r\n\"2024-02-29\",22:00,02:30,1\r\n2024-03-01,09:00,18:00,0\r\n"_s.toUtf8();
        expectTrue("create UTF8 file", file.open(QIODevice::WriteOnly) && file.write(csv) == csv.size());
        file.close();
        AttendanceMainWindow window;
        window.show();
        const auto importFile = [&](const bool accept) {
            QTimer::singleShot(0, &window, [&, accept] {
                auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                picker->selectFile(file.fileName());
                QMetaObject::invokeMethod(picker, "accept");
                QTimer::singleShot(0, &window, [&, accept] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    expectTrue("show pending skip reason and default no",
                               box->defaultButton() == box->button(QMessageBox::No) &&
                                   box->detailedText().contains(u"已有记录") &&
                                   box->detailedText().contains(u"2024-02-29"));
                    if (accept) {
                        QTimer::singleShot(0, &window, [] {
                            auto* result = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                            expectTrue("one day imported", result->text().contains(u"已导入 1 天"));
                            result->accept();
                        });
                    }
                    box->button(accept ? QMessageBox::Yes : QMessageBox::No)->click();
                });
            });
            window.findChild<QAction*>(u"importAttendance"_s)->trigger();
        };
        importFile(false);
        expectTrue("cancel writes nothing", loadRecord(store, start, { }) == std::unexpected(RecordReadError::Missing));
        importFile(true);
        const auto day = loadRecord(QSettings { }, start, { });
        expectTrue("CSV saved overnight", day && day->nextDay && day->departureTime == QTime(2, 30));
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = QApplication::activeModalWidget();
            QTimer::singleShot(0, dialog, [] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                box->button(QMessageBox::Yes)->click();
            });
            dialog->findChild<QPushButton*>(u"undoBatch"_s)->click();
        });
        window.findChild<QPushButton*>(u"batchEdit"_s)->click();
        const auto protectedDay = loadRecord(store, start.addDays(1), { });
        expectTrue("undo keeps unrelated days",
                   loadRecord(store, start, { }) == std::unexpected(RecordReadError::Missing) && protectedDay &&
                       protectedDay->state == RecordState::Pending);
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"ToolsUiTests"_s,
               { testPersonalPlan, testWorkPolicies, testReviewAndImport, testPlanning, testSearch, testExternalCsv });
}
