#include "Widgets/BatchEditDialog.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/BatchAttendance.h"
#include "Attendance/AttendanceFormatter.h"
#include "Widgets/ShiftWarnings.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QFormLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QTimeEdit>

using namespace Qt::StringLiterals;

namespace {
    QString describe(const AttendanceRecord& record)
    {
        if (record.state == RecordState::Marker) {
            return AttendanceFormatter::dayTypeName(record.dayType);
        }
        return record.arrivalTime.toString(u"HH:mm"_s) + u" – " + AttendanceFormatter::departureText(record);
    }

    bool confirm(QWidget* parent,
                 const QSettings& store,
                 const BatchAttendance::Plan& changes,
                 const bool undo,
                 const QDate today,
                 const QStringList& skipped = { })
    {
        QStringList details;
        QMap<QDate, AttendanceRecord> proposed;
        int past = 0, current = 0, future = 0;
        for (const auto& [date, change] : changes.asKeyValueRange()) {
            if (date < today) {
                ++past;
            }
            else if (date == today) {
                ++current;
            }
            else {
                ++future;
            }
            if (!undo) {
                proposed.insert(date, change.after);
            }
            else if (change.before &&
                     AttendanceSettings::loadRecord(store, date, change.after.schedule) == change.after) {
                proposed.insert(date, *change.before);
            }
            const auto before = change.before ? describe(*change.before) : u"空白"_s;
            const auto after = describe(change.after) + u"  " + AttendanceFormatter::dayTypeName(change.after.dayType);
            details << u"%1   %2 → %3"_s.arg(date.toString(Qt::ISODate), undo ? after : before, undo ? before : after);
        }
        QString message =
            u"共 %1 天（历史 %2 天，今天 %3 天，未来 %4 天）"_s.arg(changes.size()).arg(past).arg(current).arg(future);
        if (!undo && current + future && changes.first().after.state == RecordState::Complete) {
            message += u"\n今天或未来的完整记录会提前计入统计，届时不能直接打卡。";
        }
        if (!skipped.isEmpty()) {
            message += u"\n另跳过 %1 天，原因见详细信息。"_s.arg(skipped.size());
            details << u"\n已跳过："_s << skipped;
        }
        const auto overlaps = AttendanceSettings::overlapsForChanges(store, proposed);
        if (!overlaps.isEmpty()) {
            message += u'\n' + ShiftWarnings::summary(overlaps);
        }
        message += u"\n\n" + details.first();
        if (details.size() > 1) {
            message += u"\n其余日期请展开详细信息查看。";
        }
        QMessageBox box(QMessageBox::Question,
                        undo ? u"撤销上次批量编辑"_s : u"确认批量编辑"_s,
                        message,
                        QMessageBox::Yes | QMessageBox::No,
                        parent);
        box.setDefaultButton(QMessageBox::No);
        box.setDetailedText(details.join(u'\n'));
        box.setInformativeText(undo ? u"后续改动的日期将跳过。确认撤销？"_s
                                    : u"可在「批量编辑」撤销本次运行中最后一批。确认写入？"_s);
        return box.exec() == QMessageBox::Yes;
    }
} // namespace

bool BatchEditDialog::importCalendar(QWidget* parent, const WorkSchedule& schedule, BatchAttendance& batch)
{
    const auto path = QFileDialog::getOpenFileName(parent, u"导入节假日与调班"_s, { }, u"日历 (*.json)"_s);
    if (path.isEmpty()) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
        QMessageBox::warning(parent, u"无法读取"_s, u"请检查文件权限和大小（上限 1 MB）。"_s);
        return false;
    }
    const auto calendar = BatchAttendance::parseCalendar(file.read(1024 * 1024 + 1));
    if (!calendar || file.error() != QFile::NoError) {
        QMessageBox::warning(parent, u"日历无效"_s, calendar ? file.errorString() : calendar.error());
        return false;
    }
    QSettings store;
    QDialog dialog(parent);
    dialog.setWindowTitle(u"导入节假日与调班"_s);
    auto* form = new QFormLayout(&dialog);
    form->addRow(new QLabel(u"仅写入日期标注。保留打卡、请假、损坏记录和备注。"_s));
    auto* replace = new QCheckBox(u"允许替换已有的非请假标注"_s);
    form->addRow(replace);
    auto* summary = new QLabel();
    form->addRow(summary);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    auto* preview = buttons->button(QDialogButtonBox::Ok);
    preview->setText(u"预览"_s);
    form->addRow(buttons);
    BatchAttendance::Plan changes;
    const auto refresh = [&]() {
        changes = BatchAttendance::calendarPlan(*calendar, store, schedule, replace->isChecked());
        summary->setText(u"共 %1 天，变更 %2 天，跳过 %3 天。"_s.arg(calendar->size())
                             .arg(changes.size())
                             .arg(calendar->size() - changes.size()));
        preview->setEnabled(!changes.isEmpty());
    };
    refresh();
    QObject::connect(replace, &QCheckBox::toggled, &dialog, refresh);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        if (!confirm(&dialog, store, changes, false, QDate::currentDate())) {
            return;
        }
        const auto result = batch.apply(store, changes);
        if (result.failed.isValid()) {
            QMessageBox::warning(&dialog,
                                 u"导入中止"_s,
                                 u"%1 写入失败或发生冲突，已写入 %2 天。"_s.arg(result.failed.toString(Qt::ISODate))
                                     .arg(result.written));
        }
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}

bool BatchEditDialog::importAttendance(QWidget* parent, BatchAttendance& batch)
{
    QSettings store;
    const auto settings = AttendanceSettings::loadGlobalSettings(store);
    if (settings.requiresRepair || AttendanceSettings::hasNewerStorageVersion(store)) {
        QMessageBox::warning(parent, u"暂不能导入"_s, u"请先修复全局设置或更新程序。"_s);
        return false;
    }
    const auto path =
        QFileDialog::getOpenFileName(parent, u"导入外部考勤（日期,上班,下班,次日）"_s, { }, u"UTF-8 CSV (*.csv)"_s);
    if (path.isEmpty()) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(parent, u"无法读取考勤文件"_s, file.errorString());
        return false;
    }
    const auto bytes = file.read(BatchAttendance::MaxCsvBytes + 1);
    if (file.error() != QFile::NoError) {
        QMessageBox::warning(parent, u"读取中止"_s, file.errorString());
        return false;
    }
    const auto now = QDateTime::currentDateTime();
    const auto preview = BatchAttendance::previewCsv(bytes, store, now, settings.schedule, settings.plan.cycle);
    if (!preview) {
        QMessageBox::warning(parent,
                             u"未导入"_s,
                             preview.error() +
                                 u"\n示例（次日下班填 1，当天填 0）：\n日期,上班,下班,次日\n2024-02-29,21:00,02:30,1");
        return false;
    }
    if (preview->changes.isEmpty()) {
        QMessageBox box(QMessageBox::Information,
                        u"未导入"_s,
                        u"无可写入的空白日期，已跳过 %1 天。"_s.arg(preview->skipped.size()),
                        QMessageBox::Ok,
                        parent);
        box.setDetailedText(preview->skipped.join(u'\n'));
        box.exec();
        return false;
    }
    if (!confirm(parent, store, preview->changes, false, now.date(), preview->skipped)) {
        return false;
    }
    store.sync();
    if (store.status() != QSettings::NoError || AttendanceSettings::loadGlobalSettings(store) != settings) {
        QMessageBox::warning(parent, u"未导入"_s, u"设置已变化或无法读取，请重新导入。"_s);
        return false;
    }
    const auto result = batch.apply(store, preview->changes);
    if (result.failed.isValid()) {
        QMessageBox::warning(
            parent,
            u"导入中止"_s,
            u"%1 写入失败或发生冲突，已写入 %2 天，可在批量编辑中撤销。"_s.arg(result.failed.toString(Qt::ISODate))
                .arg(result.written));
    }
    else {
        QMessageBox::information(
            parent,
            u"导入完成"_s,
            u"已导入 %1 天，跳过 %2 天。可在批量编辑中撤销。"_s.arg(result.written).arg(preview->skipped.size()));
    }
    return result.written > 0;
}

bool BatchEditDialog::open(QWidget* parent,
                           const QDate month,
                           const WorkSchedule& schedule,
                           BatchAttendance& batch,
                           const ShiftCycle& cycle)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"批量编辑"_s);
    auto* form = new QFormLayout(&dialog);
    const auto dateEditor = [&](const QDate value, const QString& label) {
        auto* date = new QDateEdit(value);
        date->setDateRange(month, month.addDays(month.daysInMonth() - 1));
        date->setCalendarPopup(true);
        date->setDisplayFormat(u"yyyy-MM-dd"_s);
        form->addRow(label, date);
        return date;
    };
    auto* first = dateEditor(month, u"开始日期"_s);
    const auto monthEnd = month.addDays(month.daysInMonth() - 1);
    const auto cutoff = qBound(month, QDate::currentDate().addDays(-1), monthEnd);
    auto* last = dateEditor(cutoff, u"结束日期"_s);
    last->setObjectName(u"batchLast"_s);
    auto* weekdays = new QCheckBox(u"仅周一至周五"_s);
    weekdays->setChecked(true);
    form->addRow(weekdays);
    auto* mode = new QComboBox();
    mode->setObjectName(u"batchMode"_s);
    mode->addItems({ u"补录空白日期"_s, u"修改已有完整打卡时间"_s, u"标注空白日期"_s });
    form->addRow(u"操作"_s, mode);
    auto* future = new QCheckBox(u"包含今天及未来日期（会提前计入统计）"_s);
    future->setObjectName(u"batchFuture"_s);
    form->addRow(future);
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
    const auto updateLimit = [=]() {
        const bool allowFuture = mode->currentIndex() == 2 || future->isChecked();
        if (allowFuture && last->date() == cutoff) {
            last->setDate(monthEnd);
        }
        else if (!allowFuture && last->date() > cutoff && first->date() <= cutoff) {
            last->setDate(cutoff);
        }
    };
    QObject::connect(future, &QCheckBox::toggled, &dialog, updateLimit);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [=](const int index) {
        future->setEnabled(index != 2);
        updateLimit();
        type->setEnabled(index == 2);
        start->setEnabled(index != 2);
        end->setEnabled(index != 2);
        next->setEnabled(index != 2);
    });
    if (!batch.latest().isEmpty()) {
        auto* undo = new QPushButton(
            u"撤销上次批量编辑（%1 至 %2，%3 天）"_s
                .arg(batch.latest().firstKey().toString(Qt::ISODate), batch.latest().lastKey().toString(Qt::ISODate))
                .arg(batch.latest().size()));
        undo->setObjectName(u"undoBatch"_s);
        form->addRow(undo);
        QObject::connect(undo, &QPushButton::clicked, &dialog, [&]() {
            QSettings store;
            if (!confirm(&dialog, store, batch.latest(), true, QDate::currentDate())) {
                return;
            }
            const auto result = batch.undo(store);
            QStringList messages;
            if (result.failed.isValid()) {
                messages << u"%1 撤销失败，可重试。"_s.arg(result.failed.toString(Qt::ISODate));
            }
            for (const auto& date : result.conflicts) {
                messages << u"%1 已更改或无法读取，已跳过。"_s.arg(date.toString(Qt::ISODate));
            }
            if (!messages.isEmpty()) {
                QMessageBox::warning(&dialog, u"已撤销 %1 天"_s.arg(result.written), messages.join(u'\n'));
            }
            dialog.accept();
        });
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(u"预览"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        QSettings store;
        const auto today = QDate::currentDate();
        const BatchAttendance::Options options { .first = first->date(),
                                                 .last = last->date(),
                                                 .mode = static_cast<BatchAttendance::Mode>(mode->currentIndex()),
                                                 .weekdaysOnly = weekdays->isChecked(),
                                                 .includeTodayAndFuture = future->isChecked(),
                                                 .marker = static_cast<DayType>(type->currentData().toInt()),
                                                 .arrival = start->time(),
                                                 .departure = end->time(),
                                                 .nextDay = next->isChecked(),
                                                 .cycle = cycle };
        const auto data = AttendanceSettings::loadMonth(store, month, schedule);
        const auto changes = BatchAttendance::plan(options, today, schedule, data);
        if (!changes || changes->isEmpty()) {
            QMessageBox::information(&dialog,
                                     u"批量编辑"_s,
                                     changes ? u"没有符合条件的变更。默认跳过今天及未来的打卡。"_s : changes.error());
            return;
        }
        if (!confirm(&dialog, store, *changes, false, today)) {
            return;
        }
        const auto result = batch.apply(store, *changes);
        if (result.failed.isValid()) {
            QMessageBox::warning(&dialog,
                                 u"写入中止"_s,
                                 u"%1 记录已变化或写入失败。此前已保存 %2 天，后续日期未修改。"_s
                                     .arg(result.failed.toString(Qt::ISODate))
                                     .arg(result.written));
        }
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}
