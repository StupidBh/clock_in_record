#include "Widgets/AttendanceTools.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <array>

using namespace Qt::StringLiterals;
using AttendanceFormatter::formatMinutes;

bool AttendanceTools::editRange(QWidget* parent, QDate month, const WorkSchedule& schedule)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"批量编辑"_s);
    auto* form = new QFormLayout(&dialog);
    const auto dateEditor = [&](QDate value, const QString& label) {
        auto* date = new QDateEdit(value);
        date->setDateRange(month, month.addDays(month.daysInMonth() - 1));
        date->setCalendarPopup(true);
        date->setDisplayFormat(u"yyyy-MM-dd"_s);
        form->addRow(label, date);
        return date;
    };
    auto* first = dateEditor(month, u"开始日期"_s);
    auto* last = dateEditor(month.addDays(month.daysInMonth() - 1), u"结束日期"_s);
    auto* weekdays = new QCheckBox(u"仅周一至周五"_s);
    weekdays->setChecked(true);
    form->addRow(weekdays);
    auto* mode = new QComboBox();
    mode->setObjectName(u"batchMode"_s);
    mode->addItems({ u"补录空白日期"_s, u"修改已有完整打卡时间"_s, u"标注空白日期"_s });
    form->addRow(u"操作"_s, mode);
    auto* type = new QComboBox();
    for (auto value : { DayType::Workday, DayType::Rest, DayType::Holiday, DayType::Leave }) {
        type->addItem(AttendanceFormatter::dayTypeName(value), static_cast<int>(value));
    }
    form->addRow(u"日期类型"_s, type);
    type->setEnabled(false);
    auto* start = new QTimeEdit(schedule.workStartTime);
    auto* end = new QTimeEdit(schedule.workEndTime);
    start->setDisplayFormat(u"HH:mm"_s);
    end->setDisplayFormat(u"HH:mm"_s);
    auto* next = new QCheckBox(u"次日离开"_s);
    form->addRow(u"到达"_s, start);
    form->addRow(u"离开"_s, end);
    form->addRow(next);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [=](int index) {
        type->setEnabled(index == 2);
        start->setEnabled(index != 2);
        end->setEnabled(index != 2);
        next->setEnabled(index != 2);
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(u"预览"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        QSettings store;
        const bool overwrite = mode->currentIndex() == 1;
        QMap<QDate, AttendanceRecord> changes;
        QStringList dates;
        for (QDate date = first->date(); date <= last->date(); date = date.addDays(1)) {
            if (weekdays->isChecked() && isWeekend(date)) {
                continue;
            }
            auto existing = AttendanceSettings::loadRecord(store, date, schedule);
            if (overwrite ? (!existing || existing->state != RecordState::Complete)
                          : (existing || existing.error() != AttendanceSettings::RecordReadError::Missing)) {
                continue;
            }
            auto record = existing.value_or(AttendanceRecords::createRecord(date, schedule));
            if (mode->currentIndex() == 2) {
                AttendanceRecords::setDayType(record, date, static_cast<DayType>(type->currentData().toInt()));
                record.state = RecordState::Marker;
                record.arrivalTime = { };
                record.departureTime = { };
            }
            else {
                record.arrivalTime = start->time();
                record.departureTime = end->time();
                record.nextDay = next->isChecked();
                if (!WorkTimeCalculator::hasValidAttendanceRange(record)) {
                    QMessageBox::warning(&dialog, u"时间无效"_s, u"每班须在 1 分钟至 24 小时之间。"_s);
                    return;
                }
            }
            changes.insert(date, record);
            dates << QString::number(date.day());
        }
        if (changes.isEmpty()) {
            QMessageBox::information(&dialog, u"批量编辑"_s, u"所选范围没有符合条件的日期。"_s);
            return;
        }
        const auto preview =
            u"%1：%2，共 %3 天。\n%4：%5 日\n确认写入？"_s
                .arg(mode->currentText(),
                     mode->currentIndex() == 2
                         ? type->currentText()
                         : start->text() + u" 至 " + AttendanceFormatter::departureText(changes.first()))
                .arg(changes.size())
                .arg(month.toString(u"yyyy-MM"_s), dates.join(u"、"));
        if (QMessageBox::question(&dialog,
                                  u"确认批量编辑"_s,
                                  preview,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        int written = 0;
        for (const auto& [date, record] : std::as_const(changes).asKeyValueRange()) {
            if (!AttendanceSettings::saveRecord(store, date, record)) {
                QMessageBox::warning(
                    &dialog,
                    u"写入中止"_s,
                    u"%1 写入失败。此前已保存 %2 天，后续日期未修改。"_s.arg(date.toString(Qt::ISODate)).arg(written));
                break;
            }
            ++written;
        }
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}
