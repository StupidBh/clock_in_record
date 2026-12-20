#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Settings/AttendanceBackup.h"
#include "Settings/TimeSettingDialog.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Widgets/AnomalyDialog.h"
#include <QFileDialog>
#include <QListWidget>
#include <QAction>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QJsonDocument>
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

    void testWorkPolicies()
    {
        QSettings store;
        store.clear();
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
        expectFalse("no automatic punches", hasRecord(store, first));
        const auto shift = TimeSettingDialog(first).record();
        expectTrue("weekend early shift",
                   shift.arrivalTime == QTime(8, 0) && shift.dayType == DayType::Workday && shift.needAverageCal);
        const auto blank = AttendanceStatistics::buildMonthlyReport(first, { }, { }, settings.monthlyRules());
        const auto forecast = AttendanceStatistics::planMonth(blank, first, settings.schedule, cycle);
        expectTrue("roster drives projection and review",
                   forecast.departures.size() == 15 && forecast.departures.contains(first) &&
                       AnomalyDialog::issues({ }, first, first.addDays(4), cycle).keys() ==
                           QList<QDate> { first, first.addDays(2) });
        auto marker = AttendanceRecords::createRecord(first, { });
        marker.state = RecordState::Marker;
        marker.arrivalTime = marker.departureTime = { };
        AttendanceRecords::setDayType(marker, first, DayType::Holiday);
        expectTrue("manual holiday overrides cycle",
                   AttendanceRecords::planned(first, { }, cycle, &marker).dayType == DayType::Holiday);
        expectTrue("cycle punch", punchIn(store, QDateTime(first, QTime(8, 0)), { }, { }, cycle));
        const auto pending = loadRecord(store, first, { });
        expectTrue("saved snapshot wins",
                   pending && pending->schedule == early && pending->dayType == DayType::Workday &&
                       AttendanceRecords::planned(first, { }, { }, &*pending) == *pending);
        auto work = AttendanceRecords::createRecord(first.addDays(2), { });
        work.departureTime = QTime(19, 30);
        auto rest = AttendanceRecords::createRecord(first.addDays(1), { });
        AttendanceRecords::setDayType(rest, first.addDays(1), DayType::Rest);
        rest.departureTime = QTime(10, 0);
        auto holiday = rest;
        AttendanceRecords::setDayType(holiday, first, DayType::Holiday);
        auto deficit = AttendanceRecords::createRecord(first.addDays(3), { });
        deficit.arrivalTime = QTime(10, 0);
        const auto report = AttendanceStatistics::buildMonthlyReport(first,
                                                                     { { first, holiday },
                                                                       { first.addDays(1), rest },
                                                                       { first.addDays(2), work },
                                                                       { first.addDays(3), deficit } },
                                                                     { },
                                                                     { true, true, 0 });
        const auto estimate = plan.pay.estimate(report);
        expectTrue("raw bands unaffected by monthly offset",
                   report.totals.offsetMinutes == 60 &&
                       estimate.cents == std::array<qint64, 3> { 7500, 10000, 15000 } && estimate.total() == 32500);
        QTemporaryDir dir;
        const auto path = dir.filePath(u"policies.json"_s);
        const auto backup = AttendanceBackup::capture(store);
        expectTrue("backup includes personal rules",
                   backup && AttendanceBackup::write(path, *backup) && AttendanceBackup::read(path) == *backup);
        expectTrue("remove policies", saveGlobalSettings(store, original));
        const auto clean = AttendanceBackup::capture(store);
        expectTrue("selective keeps settings, full restores policy",
                   clean && backup && AttendanceBackup::preview(*clean, *backup, { }).result.settings == original &&
                       AttendanceBackup::restore(store, *clean, *backup, dir.filePath(u"before.json"_s)) &&
                       loadGlobalSettings(QSettings { }) == settings);
        expectTrue("seed fallback", saveGlobalSettings(store, settings));
        auto broken = plan.toJson();
        broken.remove(u"pay"_s);
        store.setValue(u"settings/slots/%1/plan"_s.arg(store.value(u"settings/activeSlot"_s).toInt()),
                       QJsonDocument(broken).toJson());
        store.sync();
        const auto fallback = loadGlobalSettings(QSettings { });
        expectTrue("corrupt profile falls back", fallback.requiresRepair && fallback.plan == plan);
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

    void testExternalCsv()
    {
        QSettings store;
        store.clear();
        const QDate start(2024, 2, 29);
        const QDateTime now(QDate(2024, 3, 4), QTime(12, 0));
        const QByteArray header = "date,arrival,departure,nextDay\n";
        const QByteArray leap = "2024-02-29,22:00,02:30,1\n";
        auto early = WorkSchedule { };
        early.workStartTime = QTime(8, 0);
        const ShiftCycle cycle { start, start.addDays(5), { early, std::nullopt } };
        const auto read = [&](const QByteArray& bytes) {
            return BatchAttendance::previewCsv(bytes, store, now, { }, cycle);
        };
        expectFalse("refuse duplicates", read(header + leap + leap).has_value());
        expectFalse("reject bad leap date", read(header + "2023-02-29,09:00,18:00,0").has_value());
        expectFalse("no inferred overnight", read(header + "2024-02-29,22:00,06:00,0").has_value());
        expectFalse("no overlong shifts", read(header + "2024-02-29,08:00,09:00,1").has_value());
        expectFalse("invalid UTF8", read(header + leap + "\xff").has_value());
        expectFalse("reject oversize CSV", read(QByteArray(BatchAttendance::MaxCsvBytes + 1, ' ')).has_value());
        expectFalse("no truncated rows", read(header + leap + "2024-03-01,09:00,,0").has_value());
        expectTrue("protect pending day", punchIn(store, QDateTime(start.addDays(1), QTime(9, 0)), { }));
        store.setValue(u"2024-03-02/slots/1/note"_s, u"orphan"_s);
        store.sync();
        const auto preview = read(
            header + leap +
            "2024-03-01,09:00,18:00,0\n2024-03-02,09:00,18:00,0\n2024-03-03,20:00,13:00,1\n2024-03-04,09:00,12:01,0");
        expectTrue("skip pending, orphan and future departures",
                   preview && preview->skipped.size() == 4 && preview->changes.size() == 1 &&
                       preview->changes.value(start).after.schedule == early &&
                       preview->changes.value(start).after.nextDay);
        expectFalse("preview writes nothing", hasRecord(store, start));
        QTemporaryDir dir;
        QFile file(dir.filePath(u"external.csv"_s));
        const QByteArray csv =
            QByteArray::fromHex("efbbbf") +
            u"日期,上班,下班,次日\r\n\"2024-02-29\",22:00,02:30,1\r\n2024-03-01,09:00,18:00,0\r\n"_s.toUtf8();
        expectTrue("create UTF8 file", file.open(QIODevice::WriteOnly) && file.write(csv) == csv.size());
        file.close();
        AttendanceMainWindow window;
        window.show();
        const auto importFile = [&](bool accept) {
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
        expectFalse("cancel writes nothing", hasRecord(store, start));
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
                   !hasRecord(store, start) && protectedDay && protectedDay->state == RecordState::Pending &&
                       store.contains(u"2024-03-02/slots/1/note"_s));
        store.clear();
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"ToolsUiTests"_s,
               { testPersonalPlan, testWorkPolicies, testReviewAndImport, testPlanning, testSearch, testExternalCsv });
}
