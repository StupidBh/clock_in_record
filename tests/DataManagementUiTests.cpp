#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Settings/AttendanceBackup.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QUuid>

using namespace UiTest;

namespace {
    void testBatchProtection()
    {
        QSettings store;
        AttendanceMainWindow window;
        window.resize(720, 520);
        window.show();
        QApplication::processEvents();
        const auto today = QDate::currentDate();
        const QDate first(today.year(), today.month(), 1);
        auto* batch = window.findChild<QPushButton*>(u"batchEdit"_s);
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = QApplication::activeModalWidget();
            auto* last = dialog->findChild<QDateEdit*>(u"batchLast"_s);
            auto* future = dialog->findChild<QCheckBox*>(u"batchFuture"_s);
            expectTrue("safe default", last->date() == qMax(first, today.addDays(-1)) && !future->isChecked());
            future->click();
            expectTrue("explicit opt in", last->date() == first.addDays(first.daysInMonth() - 1));
            future->click();
            dialog->findChild<QComboBox*>(u"batchMode"_s)->setCurrentIndex(2);
            expectTrue("future markers permitted", !future->isEnabled() && last->date().day() == first.daysInMonth());
            dialog->close();
        });
        batch->click();
        AttendanceRecord night;
        night.arrivalTime = QTime(22, 0);
        night.departureTime = QTime(10, 0);
        night.nextDay = true;
        expectTrue("seed January night", AttendanceSettings::saveRecord(store, QDate(2024, 1, 31), night));
        window.findChild<CustomCalendarWidget*>()->setCurrentPage(2024, 2);
        QApplication::processEvents();
        for (int step = 0; step < 2; ++step) {
            QTimer::singleShot(0, &window, [&]() {
                auto* dialog = QApplication::activeModalWidget();
                QTimer::singleShot(0, dialog, [&]() {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    expectTrue("batch differences",
                               box && box->defaultButton() == box->button(QMessageBox::No) &&
                                   box->detailedText().contains(u"2024-02-29") &&
                                   box->detailedText().contains(u"空白"));
                    expectTrue("batch checks adjacent month, undo removes the overlap",
                               box && box->text().contains(u"班次重叠 1小时") == (step == 0));
                    if (box) {
                        box->button(QMessageBox::Yes)->click();
                    }
                });
                if (!step) {
                    dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
                }
                else {
                    dialog->findChild<QPushButton*>(u"undoBatch"_s)->click();
                }
            });
            batch->click();
            const auto saved = AttendanceSettings::loadRecord(store, QDate(2024, 2, 29), { });
            expectTrue("fill and undo through UI",
                       step == 0 ? saved.has_value()
                                 : saved == std::unexpected(AttendanceSettings::RecordReadError::Missing));
        }
    }

    void testBackupUi()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir dir;
        QSettings store;
        const auto day = QDate::currentDate();
        AttendanceSettings::GlobalSettings settings;
        settings.targetOvertimeMinutes = 75;
        expectTrue("seed backup",
                   dir.isValid() && AttendanceSettings::saveGlobalSettings(store, settings) &&
                       AttendanceSettings::saveRecord(store, day, { }));
        const auto original = AttendanceBackup::capture(store);
        const auto path = dir.filePath(u"backup.json"_s);
        AttendanceMainWindow window;
        window.resize(720, 520);
        window.show();
        QApplication::processEvents();
        auto* manage = window.findChild<QPushButton*>(u"manageData"_s);
        expectTrue("data button fits compact window",
                   manage && !manage->visibleRegion().isEmpty() && window.width() == 720);
        const auto selectFile = [&]() {
            auto* file = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            expectTrue("file chooser opens", file != nullptr);
            if (file) {
                file->selectFile(path);
                QMetaObject::invokeMethod(file, "accept");
            }
        };
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = QApplication::activeModalWidget();
            QTimer::singleShot(0, dialog, []() {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                expectTrue("readable store", box && box->text().contains(u"1 天"));
                if (box) {
                    box->accept();
                }
            });
            dialog->findChild<QPushButton*>(u"checkData"_s)->click();
            QTimer::singleShot(0, dialog, selectFile);
            dialog->findChild<QPushButton*>(u"exportBackup"_s)->click();
            dialog->close();
        });
        manage->click();
        expectTrue("export matches snapshot", original && AttendanceBackup::read(path) == *original);
        expectTrue("remove saved day", AttendanceSettings::removeRecord(store, day));
        settings.targetOvertimeMinutes = 60;
        expectTrue("modify settings", AttendanceSettings::saveGlobalSettings(store, settings));
        const auto before = AttendanceBackup::capture(store);
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = QApplication::activeModalWidget();
            QTimer::singleShot(0, dialog, [&]() {
                selectFile();
                QTimer::singleShot(0, &window, [&]() {
                    auto* preview = QApplication::activeModalWidget();
                    auto* mode = preview->findChild<QComboBox*>(u"restoreMode"_s);
                    expectTrue("default merge", mode && mode->currentIndex() == 0);
                    if (!mode) {
                        preview->close();
                        return;
                    }
                    mode->setCurrentIndex(3);
                    QTimer::singleShot(0, preview, [&]() {
                        auto* confirm = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                        expectTrue("restore opt in",
                                   confirm && confirm->defaultButton() == confirm->button(QMessageBox::No));
                        if (confirm) {
                            confirm->button(QMessageBox::Yes)->click();
                        }
                        QTimer::singleShot(0, &window, []() {
                            auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                            expectTrue("restore completed", message && message->windowTitle() == u"恢复完成");
                            if (message) {
                                message->accept();
                            }
                        });
                    });
                    preview->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                });
            });
            dialog->findChild<QPushButton*>(u"importBackup"_s)->click();
            dialog->close();
        });
        manage->click();
        expectTrue("restored settings and day",
                   original && AttendanceBackup::capture(store) == *original &&
                       window.findChild<QDoubleSpinBox*>(u"targetOvertimeHoursSpinBox"_s)->value() == 1.25 &&
                       window.findChild<QLabel*>(u"todayStatus"_s)->text() == u"已下班");
        const auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        QDir folder(root + u"/Backups");
        const auto files = folder.entryList({ u"*.json"_s }, QDir::Files);
        expectTrue("safety backup",
                   before && files.size() == 1 && AttendanceBackup::read(folder.filePath(files.first())) == *before);
        if (root.endsWith(QCoreApplication::applicationName()) && files.size() == 1) {
            folder.remove(files.first());
            QDir().rmdir(folder.path());
            QDir().rmdir(root);
        }
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"DataManagementUiTests-"_s + QUuid::createUuid().toString(QUuid::Id128),
               { testBatchProtection, testBackupUi });
}
