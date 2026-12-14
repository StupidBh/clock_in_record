#include "UiTest.h"
#include "Application/AttendanceMainWindow.h"
#include "Calendar/CustomCalendarWidget.h"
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
        store.clear();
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
            expectTrue("fill and undo through UI",
                       AttendanceSettings::hasRecord(store, QDate(2024, 2, 29)) == (step == 0));
        }
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"DataManagementUiTests-"_s + QUuid::createUuid().toString(QUuid::Id128),
               { testBatchProtection });
}
