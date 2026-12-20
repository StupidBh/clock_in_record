#include "UiTest.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/TimeSettingDialog.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QTimeEdit>
#include <QTabWidget>
#include <QPushButton>

using namespace UiTest;
using namespace AttendanceSettings;

namespace {
    void splitShift()
    {
        QSettings store;
        const QDate date(2026, 6, 1);
        AttendanceRecord split;
        split.details.gaps = { { 720, 840 } };
        expectTrue("seed split shift", saveRecord(store, date, split));
        TimeSettingDialog dialog(date);
        dialog.show();
        QTimer::singleShot(0, &dialog, []() {
            auto* form = QApplication::activeModalWidget();
            const auto starts = form->findChildren<QTimeEdit*>(u"shiftStart"_s);
            expectTrue("edit work rows",
                       starts.size() == 2 && starts.last()->time() == QTime(14, 0) &&
                           form->findChild<QTimeEdit*>(u"shiftEnd"_s)->time() == QTime(12, 0));
            starts.last()->setTime(QTime(11, 0));
            expectFalse("overlap disables apply",
                        form->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            starts.last()->setTime(QTime(14, 0));
            form->findChild<QTabWidget*>()->setCurrentIndex(1);
            form->findChild<QPushButton*>(u"addLeave"_s)->click();
            form->findChild<QTimeEdit*>(u"leaveStart"_s)->setTime(QTime(11, 30));
            form->findChild<QTimeEdit*>(u"leaveEnd"_s)->setTime(QTime(14, 30));
            form->findChild<QLineEdit*>(u"note"_s)->setText(u"=test,\"A\""_s);
            form->findChild<QLineEdit*>(u"tags"_s)->setText(u"外出，会议,外出"_s);
            form->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        dialog.findChild<QPushButton*>(u"dayDetails"_s)->click();
        const auto day = dialog.record();
        expectTrue("editor preserves gaps and applies partial leave",
                   day.details.gaps == split.details.gaps && day.details.leave == QList<MinuteRange> { { 690, 870 } });
        expectTrue("deduplicate tags without altering note",
                   day.details.tags == QStringList { u"外出"_s, u"会议"_s } && day.details.note == u"=test,\"A\"");
        expectTrue("editor refreshes actual minutes",
                   dialog.findChild<QLabel*>(u"actualWorkValueLabel"_s)->text() == u"6小时");
        dialog.findChild<QPushButton*>(u"primaryButton"_s)->click();
        expectTrue("reopen day", TimeSettingDialog(date).record() == day);
    }

    void automaticMarkerUnderCycle()
    {
        QSettings store;
        const QDate monday(2026, 6, 1), saturday(2026, 6, 6);
        WorkSchedule early;
        early.workStartTime = QTime(8, 0);
        GlobalSettings rules;
        rules.plan.cycle = { .first = monday, .last = saturday, .days = { std::nullopt, early } };
        expectTrue("enable alternating cycle", saveGlobalSettings(store, rules));
        for (const auto date : { monday, saturday }) {
            auto marker = AttendanceRecords::createRecord(date, { });
            marker.state = RecordState::Marker;
            marker.arrivalTime = marker.departureTime = { };
            marker.details.note = u"原备注"_s;
            expectTrue("seed automatic marker", saveRecord(store, date, marker));
            TimeSettingDialog editor(date);
            editor.show();
            expectTrue("opening preserves automatic marker", editor.record() == marker);
            QTimer::singleShot(0, &editor, [] {
                auto* form = QApplication::activeModalWidget();
                form->findChild<QLineEdit*>(u"note"_s)->setText(u"新备注"_s);
                form->findChild<QLineEdit*>(u"tags"_s)->setText(u"项目"_s);
                form->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
            editor.findChild<QPushButton*>(u"dayDetails"_s)->click();
            editor.findChild<QPushButton*>(u"primaryButton"_s)->click();
            marker.details.note = u"新备注"_s;
            marker.details.tags = { u"项目"_s };
            expectTrue("only details changed", loadRecord(QSettings { }, date, { }) == marker);
            TimeSettingDialog reopened(date);
            auto* state = reopened.findChild<QComboBox*>(u"recordState"_s);
            state->setCurrentIndex(static_cast<int>(RecordState::Pending));
            const auto punch = reopened.record();
            expectTrue("first punch follows cycle",
                       date == monday ? punch.dayType == DayType::Rest && punch.allWorkIsOvertime
                                      : punch.dayType == DayType::Workday && punch.needAverageCal &&
                                            punch.arrivalTime == early.workStartTime);
            state->setCurrentIndex(static_cast<int>(RecordState::Marker));
            expectTrue("return to marker restores original rules", reopened.record() == marker);
            if (date == saturday) {
                reopened.findChild<QComboBox*>(u"dayType"_s)->setCurrentIndex(static_cast<int>(DayType::Rest));
                reopened.findChild<QPushButton*>(u"primaryButton"_s)->click();
                AttendanceRecords::setDayType(marker, date, DayType::Rest);
                expectTrue("manual override persists", loadRecord(QSettings { }, date, { }) == marker);
            }
        }
        expectTrue("remove cycle and punch regular Monday",
                   saveGlobalSettings(store, { }) && punchIn(store, { monday, QTime(9, 0) }, { }) &&
                       punchOut(store, monday, { monday, QTime(18, 0) }));
        const auto day = loadRecord(QSettings { }, monday, { });
        expectTrue("ordinary work is not overtime after cycle removal",
                   day && day->dayType == DayType::Automatic && day->needAverageCal && !day->allWorkIsOvertime);
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc, argv, u"DayDetailsUiTests"_s, { splitShift, automaticMarkerUnderCycle });
}
