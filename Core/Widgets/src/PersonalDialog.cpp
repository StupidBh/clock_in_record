#include "Widgets/PersonalDialog.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include "Settings/AttendanceSettings.h"
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

using namespace Qt::StringLiterals;
using namespace AttendanceSettings;
using AttendanceFormatter::formatMinutes;

namespace {
    QWidget* templatePage(GlobalSettings& draft)
    {
        auto* page = new QWidget();
        auto* layout = new QVBoxLayout(page);
        auto* hint = new QLabel(u"将当前全局作息另存为模板，或选择已有模板修改。切换模板会保留草稿。"_s);
        hint->setWordWrap(true);
        layout->addWidget(hint);
        auto* names = new QComboBox();
        names->setObjectName(u"templateList"_s);
        names->addItem(u"当前全局作息"_s);
        names->addItems(draft.plan.templates.keys());
        layout->addWidget(names);
        auto* grid = new QGridLayout();
        layout->addLayout(grid);
        const QStringList labels { u"工作"_s, u"午休"_s, u"晚休"_s, u"餐补起算"_s };
        const QList<QTime WorkSchedule::*> fields { &WorkSchedule::workStartTime,    &WorkSchedule::workEndTime,
                                                    &WorkSchedule::lunchBreakStart,  &WorkSchedule::lunchBreakEnd,
                                                    &WorkSchedule::dinnerBreakStart, &WorkSchedule::dinnerBreakEnd,
                                                    &WorkSchedule::mealSubsidyTime };
        QList<QTimeEdit*> times;
        for (int i = 0; i < fields.size(); ++i) {
            if (i % 2 == 0) {
                grid->addWidget(new QLabel(labels[i / 2]), i / 2, 0);
            }
            auto* edit = new QTimeEdit();
            edit->setDisplayFormat(u"HH:mm"_s);
            edit->setObjectName(u"templateTime%1"_s.arg(i));
            grid->addWidget(edit, i / 2, i % 2 + 1);
            times.append(edit);
            QObject::connect(edit, &QTimeEdit::timeChanged, page, [=, &draft](const QTime time) {
                if (names->currentIndex() > 0) {
                    draft.plan.templates[names->currentText()].*fields[i] = time;
                }
            });
        }
        auto* row = new QHBoxLayout();
        auto* name = new QLineEdit();
        name->setObjectName(u"templateName"_s);
        name->setPlaceholderText(u"新模板名称"_s);
        name->setMaxLength(40);
        auto* add = new QPushButton(u"另存为模板"_s);
        add->setObjectName(u"addTemplate"_s);
        auto* use = new QPushButton(u"设为全局作息"_s);
        use->setObjectName(u"useTemplate"_s);
        auto* remove = new QPushButton(u"删除模板"_s);
        row->addWidget(name, 1);
        row->addWidget(add);
        row->addWidget(use);
        row->addWidget(remove);
        layout->addLayout(row);
        layout->addStretch();
        const auto selected = [names, &draft]() {
            return names->currentIndex() ? draft.plan.templates.value(names->currentText()) : draft.schedule;
        };
        const auto refresh = [=](const int index) {
            const auto schedule = selected();
            for (int i = 0; i < times.size(); ++i) {
                const QSignalBlocker block(times[i]);
                times[i]->setTime(schedule.*fields[i]);
                times[i]->setEnabled(index > 0);
            }
            use->setEnabled(index > 0);
            remove->setEnabled(index > 0);
        };
        QObject::connect(names, &QComboBox::currentIndexChanged, page, refresh);
        refresh(0);
        QObject::connect(add, &QPushButton::clicked, page, [=, &draft]() {
            const auto key = name->text().trimmed();
            if (key.isEmpty() || draft.plan.templates.contains(key) || draft.plan.templates.size() >= 64 ||
                key == names->itemText(0)) {
                QMessageBox::warning(page, u"作息模板"_s, u"请填写不同的名称，最多 64 个模板。"_s);
                return;
            }
            draft.plan.templates.insert(key, selected());
            names->addItem(key);
            names->setCurrentIndex(names->count() - 1);
            name->clear();
        });
        QObject::connect(use, &QPushButton::clicked, page, [=, &draft]() {
            draft.schedule = selected();
            names->setCurrentIndex(0);
        });
        QObject::connect(remove, &QPushButton::clicked, page, [names, &draft]() {
            draft.plan.templates.remove(names->currentText());
            names->removeItem(names->currentIndex());
        });
        return page;
    }

    QWidget* ledgerPage(PersonalPlan& plan)
    {
        auto* page = new QWidget();
        auto* layout = new QVBoxLayout(page);
        auto* hint = new QLabel(u"手工登记期初、获批加班转入或使用，不会自动抵扣报表。负数余额表示透支。"_s);
        hint->setWordWrap(true);
        layout->addWidget(hint);
        auto* balance = new QLabel();
        balance->setObjectName(u"balance"_s);
        layout->addWidget(balance);
        auto* table = new QTableWidget(0, 4);
        table->setHorizontalHeaderLabels({ u"日期"_s, u"变动（分）"_s, u"余额（分）"_s, u"事由"_s });
        table->verticalHeader()->hide();
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        layout->addWidget(table, 1);
        auto* row = new QHBoxLayout();
        auto* date = new QDateEdit(QDate::currentDate());
        date->setDisplayFormat(u"yyyy-MM-dd"_s);
        date->setCalendarPopup(true);
        date->setMaximumDate(QDate::currentDate());
        auto* kind = new QComboBox();
        kind->addItems({ u"转入"_s, u"使用"_s });
        auto* amount = new QSpinBox();
        amount->setRange(1, 14400);
        amount->setValue(60);
        amount->setSuffix(u" 分钟"_s);
        row->addWidget(date);
        row->addWidget(kind);
        row->addWidget(amount);
        layout->addLayout(row);
        auto* actions = new QHBoxLayout();
        auto* reason = new QLineEdit();
        reason->setObjectName(u"reason"_s);
        reason->setMaxLength(120);
        reason->setPlaceholderText(u"事由（必填）"_s);
        auto* add = new QPushButton(u"记一笔"_s);
        add->setObjectName(u"addEntry"_s);
        auto* remove = new QPushButton(u"删除所选"_s);
        actions->addWidget(reason, 1);
        actions->addWidget(add);
        actions->addWidget(remove);
        layout->addLayout(actions);
        const auto refresh = [=, &plan]() {
            int total = 0;
            table->setRowCount(static_cast<int>(plan.ledger.size()));
            int i = 0;
            for (const auto& [day, minutes, text] : plan.ledger) {
                total += minutes;
                table->setItem(i, 0, new QTableWidgetItem(day.toString(Qt::ISODate)));
                table->setItem(i, 1, new QTableWidgetItem(QString::number(minutes)));
                table->setItem(i, 2, new QTableWidgetItem(QString::number(total)));
                table->setItem(i++, 3, new QTableWidgetItem(text));
            }
            balance->setText(u"调休余额：" + formatMinutes(total));
            table->scrollToBottom();
            remove->setEnabled(!plan.ledger.isEmpty());
        };
        refresh();
        QObject::connect(add, &QPushButton::clicked, page, [=, &plan]() {
            if (reason->text().trimmed().isEmpty() || plan.ledger.size() >= 4096) {
                QMessageBox::warning(page, u"调休"_s, u"请填写事由，最多 4096 笔。"_s);
                return;
            }
            const int delta = kind->currentIndex() ? -amount->value() : amount->value();
            plan.ledger.append({ date->date(), delta, reason->text().trimmed() });
            std::ranges::stable_sort(plan.ledger, { }, &TimeOffEntry::date);
            reason->clear();
            refresh();
        });
        QObject::connect(remove, &QPushButton::clicked, page, [=, &plan]() {
            if (table->currentRow() >= 0) {
                plan.ledger.removeAt(table->currentRow());
                refresh();
            }
        });
        return page;
    }
} // namespace

bool PersonalDialog::open(QWidget* parent)
{
    QSettings store;
    const auto original = loadGlobalSettings(store);
    if (original.requiresRepair || hasNewerStorageVersion(store)) {
        QMessageBox::warning(parent, u"无法编辑"_s, u"请先检查全局设置和存储版本。"_s);
        return false;
    }
    auto draft = original;
    QDialog dialog(parent);
    dialog.setWindowTitle(u"作息模板与调休余额"_s);
    dialog.resize(580, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* tabs = new QTabWidget();
    tabs->addTab(templatePage(draft), u"作息模板"_s);
    tabs->addTab(ledgerPage(draft.plan), u"调休余额"_s);
    layout->addWidget(tabs);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(u"保存"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        if (!draft.plan.valid() || !WorkTimeCalculator::hasValidSchedule(draft.schedule)) {
            QMessageBox::warning(&dialog, u"作息无效"_s, u"请检查各模板和全局作息的起止时间与休息重叠。"_s);
        }
        else if (loadGlobalSettings(store) != original || !saveGlobalSettings(store, draft)) {
            QMessageBox::warning(&dialog, u"保存失败"_s, u"全局设置已变化或无法写入，请重新打开。"_s);
        }
        else {
            dialog.accept();
        }
    });
    return dialog.exec() == QDialog::Accepted;
}
