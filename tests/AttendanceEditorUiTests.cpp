#include "UiTest.h"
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
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTableView>
#include <QTextCharFormat>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>

using namespace UiTest;

namespace {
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

    void testMarkerSchedule()
    {
        using namespace AttendanceSettings;
        QSettings store;
        store.clear();
        const QDate date(2026, 6, 1);
        AttendanceRecord marker;
        AttendanceRecords::setDayType(marker, date, DayType::Workday);
        marker.state = RecordState::Marker;
        marker.arrivalTime = marker.departureTime = { };
        GlobalSettings current;
        current.schedule.workStartTime = QTime(8, 0);
        current.schedule.mealSubsidyTime = QTime(20, 30);
        expectTrue("seed marker then change schedule",
                   saveRecord(store, date, marker) && saveGlobalSettings(store, current));
        TimeSettingDialog editor(date);
        expectTrue("marker keeps its snapshot until punched", editor.record() == marker);
        auto* mode = editor.findChild<QComboBox*>(u"recordState"_s);
        mode->setCurrentIndex(static_cast<int>(RecordState::Pending));
        expectTrue("marker prefills current start", editor.record().arrivalTime == QTime(8, 0));
        editor.findChild<QTimeEdit*>(u"arrivalEdit"_s)->setTime(QTime(9, 0));
        const auto draft = editor.record();
        mode->setCurrentIndex(static_cast<int>(RecordState::Complete));
        expectTrue("new shift previews current standard",
                   editor.findChild<QLabel*>(u"calculationResultLabel"_s)->text().contains(u"缺少标准工时 1小时"));
        expectTrue("save manual shift",
                   clickWithoutUnexpectedMessageBox(*editor.findChild<QPushButton*>(u"primaryButton"_s)));
        const auto manual = loadRecord(QSettings { }, date, { });
        expectTrue("manual shift uses current schedule", manual && manual->schedule == current.schedule);
        expectTrue("start same marked shift",
                   saveRecord(store, date, marker) && punchIn(store, { date, QTime(9, 0) }, current.schedule));
        expectTrue("draft matches both entry points", loadRecord(QSettings { }, date, { }) == draft);
        expectTrue("change defaults again", saveGlobalSettings(store, { }));
        TimeSettingDialog pending(date);
        expectTrue("started shift retains its snapshot", pending.record() == draft);
        expectTrue("completed shift matches manual entry",
                   punchOut(store, date, { date, QTime(18, 0) }) && loadRecord(QSettings { }, date, { }) == manual);
        store.clear();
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

    void testClearDeparture()
    {
        QSettings store;
        store.clear();
        const QDate date(2026, 6, 4);
        auto original = AttendanceRecords::createRecord(date, { });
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

    void testOverlapConfirmation()
    {
        QSettings store;
        store.clear();
        const QDate date(2024, 3, 1);
        AttendanceRecord night;
        night.arrivalTime = QTime(22, 0);
        night.departureTime = QTime(10, 0);
        night.nextDay = true;
        expectTrue("seed previous night", AttendanceSettings::saveRecord(store, date.addDays(-1), night));
        TimeSettingDialog editor(date);
        editor.show();
        for (const auto choice : { QMessageBox::Cancel, QMessageBox::Yes }) {
            bool prompted = false;
            QTimer::singleShot(0, &editor, [&]() {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (box) {
                    prompted = box->text().contains(u"2024-02-29") && box->text().contains(u"班次重叠 1小时") &&
                               box->defaultButton() == box->button(QMessageBox::Cancel);
                    if (auto* button = box->button(choice)) {
                        button->click();
                    }
                    else {
                        box->reject();
                    }
                }
            });
            editor.findChild<QPushButton*>(u"primaryButton"_s)->click();
            expectTrue("overlap warning defaults to cancel", prompted);
            expectTrue("only explicit approval writes the overlapping day",
                       AttendanceSettings::hasRecord(store, date) == (choice == QMessageBox::Yes));
        }
        expectTrue("previous shift untouched", AttendanceSettings::loadRecord(store, date.addDays(-1), { }) == night);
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
} // namespace

int main(int argc, char* argv[])
{
    return run(argc,
               argv,
               u"AttendanceEditorUiTests"_s,
               { testRecordActions,
                 testPendingScheduleSnapshot,
                 testMarkerSchedule,
                 testCorruptRecordDialog,
                 testTimeRangeFeedback,
                 testWeekendOption,
                 testClearDeparture,
                 testOverlapConfirmation,
                 testLeaveRoundTrip });
}
