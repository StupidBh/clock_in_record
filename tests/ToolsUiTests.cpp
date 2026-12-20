#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Settings/AttendanceBackup.h"
#include "Settings/TimeSettingDialog.h"
#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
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
} // namespace

int main(int argc, char* argv[])
{
    return run(argc, argv, u"ToolsUiTests"_s, { testPersonalPlan });
}
