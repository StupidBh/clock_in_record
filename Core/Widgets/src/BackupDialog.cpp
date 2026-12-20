#include "Widgets/BackupDialog.h"
#include "Attendance/AttendanceFormatter.h"
#include "Settings/AttendanceBackup.h"
#include "Widgets/ShiftWarnings.h"
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace AttendanceBackup;

namespace {
    QString description(const AttendanceRecord& record)
    {
        QString text = AttendanceFormatter::dayTypeName(record.dayType);
        if (record.state != RecordState::Marker) {
            text += u" " + record.arrivalTime.toString(u"HH:mm"_s) + u"–" + AttendanceFormatter::departureText(record);
        }
        return text;
    }

    QString details(const AttendanceRecord& record)
    {
        const auto& schedule = record.schedule;
        const auto range = [](const QTime start, const QTime end) {
            return start.toString(u"HH:mm"_s) + u"–" + end.toString(u"HH:mm"_s);
        };
        return u"%1，%2，%3\n作息 %4，午休 %5，晚休 %6，餐补 %7"_s.arg(
            description(record),
            record.needAverageCal ? u"计入目标"_s : u"不计目标"_s,
            record.allWorkIsOvertime ? u"全计加班"_s : u"按时段计算"_s,
            range(schedule.workStartTime, schedule.workEndTime),
            range(schedule.lunchBreakStart, schedule.lunchBreakEnd),
            range(schedule.dinnerBreakStart, schedule.dinnerBreakEnd),
            schedule.mealSubsidyTime.toString(u"HH:mm"_s) + u'\n' +
                AttendanceFormatter::dayDetails(record.details).join(u'\n'));
    }

    bool chooseRestore(QWidget* parent,
                       QSettings& store,
                       const Snapshot& local,
                       const Snapshot& incoming,
                       const QString& folder)
    {
        QDialog dialog(parent);
        dialog.setWindowTitle(u"恢复预览"_s);
        dialog.resize(540, 340);
        auto* form = new QFormLayout(&dialog);
        auto* mode = new QComboBox();
        mode->setObjectName(u"restoreMode"_s);
        mode->addItems({ u"仅补空白日期"_s,
                         u"导入指定范围并覆盖同日记录"_s,
                         u"补空白并逐日选择冲突"_s,
                         u"完整恢复（替换全部记录及设置）"_s });
        form->addRow(u"恢复方式"_s, mode);
        auto* range = new QWidget();
        auto* line = new QHBoxLayout(range);
        line->setContentsMargins(0, 0, 0, 0);
        const auto editor = [&](const QDate date) {
            auto* field = new QDateEdit();
            field->setDateRange(QDate(1, 1, 1), QDate(9999, 12, 31));
            field->setCalendarPopup(true);
            field->setDisplayFormat(u"yyyy-MM-dd"_s);
            field->setDate(date);
            line->addWidget(field);
            return field;
        };
        auto* first = editor(incoming.records.isEmpty() ? QDate::currentDate() : incoming.records.firstKey());
        line->addWidget(new QLabel(u"至"_s));
        auto* last = editor(incoming.records.isEmpty() ? QDate::currentDate() : incoming.records.lastKey());
        form->addRow(range);
        auto* conflicts = new QListWidget();
        for (const auto& [date, record] : incoming.records.asKeyValueRange()) {
            const auto current = local.records.constFind(date);
            if (current != local.records.cend() && *current != record) {
                auto* item = new QListWidgetItem(
                    u"%1  %2 → %3"_s.arg(date.toString(Qt::ISODate), description(*current), description(record)),
                    conflicts);
                const auto diff = u"本机  %1\n备份  %2"_s.arg(details(*current), details(record));
                item->setToolTip(diff);
                item->setData(Qt::AccessibleDescriptionRole, diff);
                if (description(*current) == description(record)) {
                    item->setText(date.toString(Qt::ISODate) + u"  作息、统计选项或记录详情不同，悬停查看");
                }
                item->setData(Qt::UserRole, date);
                item->setCheckState(Qt::Unchecked);
            }
        }
        form->addRow(conflicts);
        auto* summary = new QLabel();
        summary->setWordWrap(true);
        form->addRow(summary);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText(u"恢复…"_s);
        buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
        form->addRow(buttons);
        Preview plan;
        const auto update = [&]() {
            Selection options { static_cast<Mode>(mode->currentIndex()), first->date(), last->date(), { } };
            range->setVisible(options.mode == Mode::Range);
            conflicts->setVisible(options.mode == Mode::Selected);
            for (int i = 0; i < conflicts->count(); ++i) {
                auto* item = conflicts->item(i);
                if (item->checkState() == Qt::Checked) {
                    options.overwrite.insert(item->data(Qt::UserRole).toDate());
                }
            }
            plan = preview(local, incoming, options);
            auto note =
                options.mode == Mode::Full
                    ? u"完整恢复会删除备份中不存在的日期，并替换全局设置、模板、排班、费率、年假、调休流水和托盘提醒。"_s
                    : u"保留本机设置。仅勾选的冲突日期或指定范围内的同日记录会被覆盖。"_s;
            if (!plan.overlaps.isEmpty()) {
                note += u'\n' + ShiftWarnings::summary(plan.overlaps);
            }
            summary->setText(u"备份共 %1 天，新增 %2 天，覆盖 %3 天，删除 %4 天。\n%5"_s.arg(incoming.records.size())
                                 .arg(plan.added)
                                 .arg(plan.replaced)
                                 .arg(plan.removed)
                                 .arg(note));
            buttons->button(QDialogButtonBox::Ok)->setEnabled(plan.result != local);
        };
        QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, update);
        QObject::connect(first, &QDateEdit::dateChanged, &dialog, update);
        QObject::connect(last, &QDateEdit::dateChanged, &dialog, update);
        QObject::connect(conflicts, &QListWidget::itemChanged, &dialog, update);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
            if (QMessageBox::question(&dialog,
                                      u"确认恢复"_s,
                                      summary->text() + u"\n恢复前会自动备份本机数据，并清除批量撤销历史。继续？",
                                      QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::No) != QMessageBox::Yes) {
                return;
            }
            if (folder.isEmpty() || !QDir().mkpath(folder)) {
                QMessageBox::warning(&dialog, u"无法恢复"_s, u"无法创建自动备份目录。"_s);
                return;
            }
            const auto path = QDir(folder).filePath(
                u"恢复前-%1.json"_s.arg(QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss-zzz"_s)));
            const auto result = restore(store, local, plan.result, path);
            if (result) {
                QMessageBox::information(&dialog, u"恢复完成"_s, u"恢复前备份已保存到\n"_s + path);
            }
            else {
                QMessageBox::warning(&dialog, u"恢复失败"_s, result.error());
            }
            if (result || capture(store) != local) {
                dialog.accept();
            }
        });
        update();
        return dialog.exec() == QDialog::Accepted;
    }
} // namespace

bool BackupDialog::open(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"数据管理"_s);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(
        u"备份包括全部考勤、作息、统计规则和托盘提醒。\n含排班、时薪、年假和调休等个人数据，JSON 未加密，请妥善保管。"_s);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    const auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto folder = root.isEmpty() ? QString() : QDir(root).filePath(u"Backups"_s);
    auto* check = new QPushButton(u"检查本机数据"_s);
    check->setObjectName(u"checkData"_s);
    layout->addWidget(check);
    QObject::connect(check, &QPushButton::clicked, &dialog, [&]() {
        QSettings store;
        const auto local = capture(store);
        if (local) {
            QMessageBox::information(&dialog,
                                     u"检查完成"_s,
                                     u"全局设置和 %1 天的考勤记录均可读取。"_s.arg(local->records.size()));
        }
        else {
            QMessageBox::warning(&dialog, u"数据异常"_s, local.error());
        }
    });
    auto* save = new QPushButton(u"导出完整备份…"_s);
    save->setObjectName(u"exportBackup"_s);
    layout->addWidget(save);
    QObject::connect(save, &QPushButton::clicked, &dialog, [&]() {
        QFileDialog file(&dialog, u"导出完整备份"_s);
        file.setAcceptMode(QFileDialog::AcceptSave);
        file.setNameFilter(u"JSON (*.json)"_s);
        file.setDefaultSuffix(u"json"_s);
        file.selectFile(u"考勤备份-%1.json"_s.arg(QDate::currentDate().toString(Qt::ISODate)));
        if (file.exec() != QDialog::Accepted) {
            return;
        }
        QSettings store;
        const auto snapshot = capture(store);
        if (!snapshot) {
            QMessageBox::warning(&dialog, u"备份失败"_s, snapshot.error());
            return;
        }
        const auto result = AttendanceBackup::write(file.selectedFiles().first(), *snapshot);
        if (!result) {
            QMessageBox::warning(&dialog, u"备份失败"_s, result.error());
        }
        else {
            hint->setText(u"已备份 %1 天的考勤和全部设置。请妥善保管文件。"_s.arg(snapshot->records.size()));
        }
    });
    const auto addImport = [&](const QString& label, const QString& start, const QString& name) {
        auto* button = new QPushButton(label);
        button->setObjectName(name);
        layout->addWidget(button);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, start]() {
            const auto path = QFileDialog::getOpenFileName(&dialog, u"选择完整备份"_s, start, u"JSON (*.json)"_s);
            if (path.isEmpty()) {
                return;
            }
            const auto incoming = AttendanceBackup::read(path);
            if (!incoming) {
                QMessageBox::warning(&dialog, u"无法读取备份"_s, incoming.error());
                return;
            }
            QSettings store;
            const auto local = capture(store);
            if (!local) {
                QMessageBox::warning(&dialog, u"无法恢复"_s, local.error());
                return;
            }
            if (chooseRestore(&dialog, store, *local, *incoming, folder)) {
                dialog.accept();
            }
        });
        return button;
    };
    addImport(u"从文件恢复…"_s, { }, u"importBackup"_s);
    auto* history = addImport(u"查看并恢复自动备份…"_s, folder, u"backupHistory"_s);
    history->setEnabled(!folder.isEmpty() && QDir(folder).exists());
    history->setToolTip(folder);
    return dialog.exec() == QDialog::Accepted;
}
