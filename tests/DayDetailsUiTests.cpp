#include "UiTest.h"
#include "Attendance/MonthlyCsv.h"
#include "Attendance/WorkTimeCalculator.h"
#include "Settings/AttendanceBackup.h"
#include "Settings/TimeSettingDialog.h"
#include <QComboBox>
#include <QDialogButtonBox>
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
        store.clear();
        const QDate date(2026, 6, 1);
        store.setValue(u"metadata/storageVersion"_s, 3);
        expectTrue("upgrade v3", migrateLegacyRecords(store, { }));
        expectTrue("start", punchIn(store, { date, QTime(9, 0) }, { }));
        expectTrue("first end", punchOut(store, date, { date, QTime(12, 0) }));
        expectFalse("resume must be later", resume(store, { date, QTime(12, 0) }));
        expectTrue("resume", resume(store, { date, QTime(14, 0) }));
        const auto pending = loadRecord(QSettings { }, date, { });
        expectTrue("two spans pending", pending && pending->details.gaps == QList<MinuteRange> { { 720, 840 } });
        expectTrue("resume keeps completed segments visible",
                   pending && WorkTimeCalculator::workedUntil(*pending, 840) == 180 &&
                       WorkTimeCalculator::workedUntil(*pending, 841) == 181);
        expectFalse("no empty segment", punchOut(store, date, { date, QTime(14, 0) }));
        expectTrue("last end", punchOut(store, date, { date, QTime(18, 0) }));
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
        const auto work = WorkTimeCalculator::calculateWorkTimeResult(day);
        expectTrue("break and gaps deducted once",
                   work.standardWorkMinutes == 360 && work.actualWorkMinutes == 360 && !work.missingWorkMinutes &&
                       work.leaveMinutes == 120 && day.details.tags.size() == 2);
        dialog.findChild<QPushButton*>(u"primaryButton"_s)->click();
        expectTrue("reopen day", loadRecord(QSettings { }, date, { }) == day);
        const auto csv = MonthlyCsv::render(date, { { date, day } }, { }, false, false, 0);
        expectTrue("label and escape note", csv.contains(u"备注：=test,\"\"A\"\""_s.toUtf8()));
        const auto safe =
            MonthlyCsv::render(AttendanceStatistics::buildMonthlyReport(date, { { date, day } }, { }, { }),
                               MonthlyCsv::DetailMode::Redacted);
        expectTrue("private details excluded but minutes preserved",
                   !safe.contains("=test") && !safe.contains(u"外出"_s.toUtf8()) &&
                       !safe.contains(u"离岗"_s.toUtf8()) && safe.contains("09:00,18:00,360"));
        QTemporaryDir dir;
        const auto backup = AttendanceBackup::capture(store);
        const auto file = dir.filePath(u"details.json"_s);
        expectTrue("backup round trip",
                   backup && AttendanceBackup::write(file, *backup) && AttendanceBackup::read(file) == *backup);
        const auto group = date.toString(Qt::ISODate);
        const int slot = store.value(group + u"/activeSlot").toInt();
        store.remove(group + u"/slots/%1/details"_s.arg(slot));
        store.sync();
        const auto fallback = loadRecord(QSettings { }, date, { });
        expectTrue("interrupted detail falls back", fallback && fallback->details.note.isEmpty());
        auto invalid = day;
        invalid.details.gaps.append({ 800, 900 });
        expectFalse("overlapping gaps", saveRecord(store, date, invalid));
        auto night = day;
        night.arrivalTime = QTime(22, 0);
        night.departureTime = QTime(4, 0);
        night.nextDay = true;
        night.details = { .gaps = { { 1440, 1560 } } };
        auto next = AttendanceRecord { .arrivalTime = QTime(0, 0), .departureTime = QTime(2, 0) };
        const QMap<QDate, AttendanceRecord> shifts { { date, night }, { date.addDays(1), next } };
        expectTrue("no conflict inside gap", AttendanceStatistics::shiftOverlaps(shifts, { date }).isEmpty());
        night.state = RecordState::Pending;
        night.nextDay = false;
        night.departureTime = { };
        night.details.gaps = { { 1500, 1560 } };
        next.arrivalTime = QTime(0, 10);
        next.departureTime = QTime(0, 40);
        const auto conflicts =
            AttendanceStatistics::shiftOverlaps({ { date, night }, { date.addDays(1), next } }, { date });
        expectTrue("closed overnight segment of open day conflicts",
                   conflicts.size() == 1 && conflicts.first().start == next.arrivalTime &&
                       conflicts.first().end == next.departureTime && !conflicts.first().pending);
        AttendanceRecord morning;
        morning.arrivalTime = QTime(13, 30);
        morning.details.leave = { { 540, 750 } };
        expectTrue("lunch following leave is not late",
                   WorkTimeCalculator::calculateWorkTimeResult(morning).lateMinutes == 0);
        morning.arrivalTime = QTime(9, 0);
        morning.departureTime = QTime(12, 30);
        morning.details.leave = { { 810, 1080 } };
        expectTrue("lunch before leave is not early",
                   WorkTimeCalculator::calculateWorkTimeResult(morning).earlyLeaveMinutes == 0);
    }

    void automaticMarkerUnderCycle()
    {
        QSettings store;
        store.clear();
        const QDate monday(2026, 6, 1), saturday(2026, 6, 6);
        WorkSchedule early;
        early.workStartTime = QTime(8, 0);
        GlobalSettings rules;
        rules.plan.cycle = { monday, saturday, { std::nullopt, early } };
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
                   day && day->dayType == DayType::Automatic && day->needAverageCal &&
                       WorkTimeCalculator::calculateWorkTimeResult(*day).overtimeMinutes == 0);
        store.clear();
    }
} // namespace

int main(int argc, char* argv[])
{
    return run(argc, argv, u"DayDetailsUiTests"_s, { splitShift, automaticMarkerUnderCycle });
}
