#include "Widgets/WorkPolicyDialog.h"
#include "Attendance/AttendanceFormatter.h"
#include "Settings/AttendanceSettings.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

using namespace Qt::StringLiterals;
using namespace AttendanceSettings;
using AttendanceFormatter::formatMinutes;

namespace {
    QLabel* hint(QVBoxLayout* layout, const QString& message)
    {
        auto* label = new QLabel(message);
        label->setWordWrap(true);
        layout->addWidget(label);
        return label;
    }

    QDateEdit* dateBox(const QDate initial)
    {
        auto* box = new QDateEdit();
        box->setDateRange(QDate(1, 1, 1), QDate(9999, 12, 31));
        box->setDisplayFormat(u"yyyy-MM-dd"_s);
        box->setCalendarPopup(true);
        box->setDate(initial);
        return box;
    }

    QTableWidget* tableFor(QVBoxLayout* layout, const QStringList& headers)
    {
        auto* table = new QTableWidget(0, int(headers.size()));
        table->setHorizontalHeaderLabels(headers);
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(40);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        layout->addWidget(table, 1);
        return table;
    }

    class CyclePage final : public QWidget {
    public:
        CyclePage(const GlobalSettings& settings, const QDate month) :
            m_settings(settings)
        {
            auto* layout = new QVBoxLayout(this);
            m_enabled = new QCheckBox(u"使用周期排班（取消勾选并保存将清除排班）"_s);
            m_enabled->setObjectName(u"cycleEnabled"_s);
            layout->addWidget(m_enabled);
            hint(layout, u"从首日开始循环。作息按保存时的快照执行，手动日期类型优先，不会生成打卡或修改已打卡记录。"_s);
            auto* row = new QHBoxLayout();
            const auto& cycle = settings.plan.cycle;
            const bool configured = !cycle.days.isEmpty();
            m_first = dateBox(configured ? cycle.first : month);
            m_first->setObjectName(u"cycleStart"_s);
            m_last = dateBox(configured ? cycle.last : QDate(month.year(), 12, 31));
            m_last->setObjectName(u"cycleEnd"_s);
            row->addWidget(m_first);
            row->addWidget(new QLabel(u"至"_s));
            row->addWidget(m_last);
            auto* count = new QSpinBox();
            count->setObjectName(u"cycleLength"_s);
            count->setRange(1, 56);
            count->setSuffix(u" 天一轮"_s);
            count->setValue(configured ? int(cycle.days.size()) : 7);
            row->addWidget(count);
            layout->addLayout(row);
            m_table = tableFor(layout, { u"顺序"_s, u"首轮日期"_s, u"工作作息 / 休息"_s });
            const auto refresh = [this, count] {
                m_table->setRowCount(count->value());
                for (int i = 0; i < m_table->rowCount(); ++i) {
                    const auto date = m_first->date().addDays(i);
                    m_table->setItem(i, 0, new QTableWidgetItem(QString::number(i + 1)));
                    m_table->setItem(i,
                                     1,
                                     new QTableWidgetItem(QLocale(QLocale::Chinese).toString(date, u"MM-dd ddd"_s)));
                    if (m_table->cellWidget(i, 2)) {
                        continue;
                    }
                    auto* shift = new QComboBox();
                    shift->setObjectName(u"cycleDay%1"_s.arg(i));
                    shift->addItem(u"休息"_s);
                    const auto add = [&](const QString& label, const WorkSchedule& work) {
                        shift->addItem(label + u"  " + work.workStartTime.toString(u"HH:mm"_s) + u"–" +
                                       work.workEndTime.toString(u"HH:mm"_s));
                        shift->setItemData(
                            shift->count() - 1,
                            u"午休 %1–%2，晚休 %3–%4，餐补 %5"_s.arg(work.lunchBreakStart.toString(u"HH:mm"_s),
                                                                     work.lunchBreakEnd.toString(u"HH:mm"_s),
                                                                     work.dinnerBreakStart.toString(u"HH:mm"_s),
                                                                     work.dinnerBreakEnd.toString(u"HH:mm"_s),
                                                                     work.mealSubsidyTime.toString(u"HH:mm"_s)),
                            Qt::ToolTipRole);
                    };
                    add(u"当前默认"_s, m_settings.schedule);
                    for (const auto& [name, work] : m_settings.plan.templates.asKeyValueRange()) {
                        add(name, work);
                    }
                    const auto& saved = m_settings.plan.cycle.days;
                    if (i < saved.size() && saved.at(i)) {
                        add(u"已存作息"_s, *saved.at(i));
                        shift->setCurrentIndex(shift->count() - 1);
                    }
                    else if (i >= saved.size()) {
                        shift->setCurrentIndex(isWeekend(date) ? 0 : 1);
                    }
                    m_table->setCellWidget(i, 2, shift);
                }
            };
            connect(count, &QSpinBox::valueChanged, this, refresh);
            connect(m_first, &QDateEdit::dateChanged, this, refresh);
            const auto enable = [this, count](const bool on) {
                m_first->setEnabled(on);
                m_last->setEnabled(on);
                count->setEnabled(on);
                m_table->setEnabled(on);
            };
            connect(m_enabled, &QCheckBox::toggled, this, enable);
            m_enabled->setChecked(configured);
            enable(configured);
            refresh();
        }

        [[nodiscard]] ShiftCycle value() const
        {
            if (!m_enabled->isChecked()) {
                return { };
            }
            ShiftCycle result { .first = m_first->date(), .last = m_last->date() };
            const auto templates = m_settings.plan.templates.values();
            for (int i = 0; i < m_table->rowCount(); ++i) {
                const int index = static_cast<QComboBox*>(m_table->cellWidget(i, 2))->currentIndex();
                if (index == 0) {
                    result.days.append(std::nullopt);
                }
                else if (index == 1) {
                    result.days.append(m_settings.schedule);
                }
                else if (index - 2 < templates.size()) {
                    result.days.append(templates.at(index - 2));
                }
                else {
                    result.days.append(m_settings.plan.cycle.days.at(i));
                }
            }
            return result;
        }

    private:
        const GlobalSettings& m_settings;
        QCheckBox* m_enabled;
        QDateEdit *m_first, *m_last;
        QTableWidget* m_table;
    };

    QString money(const qint64 cents)
    {
        return u"¥%1.%2"_s.arg(cents / 100).arg(cents % 100, 2, 10, u'0');
    }

    QWidget* payPage(PayRates& rates, const MonthlyReport& report)
    {
        auto* page = new QWidget();
        auto* layout = new QVBoxLayout(page);
        auto* enabled = new QCheckBox(u"启用加班费估算（仅供参考）"_s);
        enabled->setObjectName(u"payEnabled"_s);
        enabled->setChecked(rates.enabled);
        layout->addWidget(enabled);
        hint(
            layout,
            u"按本月已完成打卡的抵扣前加班分类。各类分别汇总后四舍五入到分，餐补按月报次数。金额随当前费率重算，不写入 CSV。"_s);
        auto* form = new QFormLayout();
        layout->addLayout(form);
        const auto currency = [&](const QString& name, const int initial, const int max) {
            auto* box = new QDoubleSpinBox();
            box->setRange(0, max);
            box->setDecimals(2);
            box->setSuffix(u" 元"_s);
            box->setValue(initial / 100.0);
            form->addRow(name, box);
            return box;
        };
        auto* hourly = currency(u"时薪"_s, rates.hourlyCents, 100000);
        hourly->setObjectName(u"hourlyRate"_s);
        auto* meal = currency(u"每次餐补"_s, rates.mealCents, 10000);
        std::array<QSpinBox*, 3> fields;
        const QStringList names { u"工作日"_s, u"休息日"_s, u"节假日"_s };
        for (int i = 0; i < 3; ++i) {
            fields[i] = new QSpinBox();
            fields[i]->setRange(0, 1000);
            fields[i]->setSuffix(u" %"_s);
            fields[i]->setValue(rates.percentages[i]);
            form->addRow(names[i], fields[i]);
        }
        auto* summary = hint(layout, { });
        summary->setObjectName(u"estimatedPay"_s);
        layout->addStretch();
        const auto refresh = [=, &rates, &report] {
            rates.enabled = enabled->isChecked();
            rates.hourlyCents = qRound(hourly->value() * 100);
            rates.mealCents = qRound(meal->value() * 100);
            for (int i = 0; i < 3; ++i) {
                rates.percentages[i] = fields[i]->value();
            }
            if (!rates.enabled) {
                summary->setText(u"未启用"_s);
                return;
            }
            if (!rates.hourlyCents) {
                summary->setText(u"请设置大于零的时薪。"_s);
                return;
            }
            const auto estimate = rates.estimate(report);
            QStringList lines;
            for (int i = 0; i < 3; ++i) {
                lines << names[i] + u"  " + formatMinutes(estimate.minutes[i]) + u"  " + money(estimate.cents[i]);
            }
            lines << u"餐补  " + money(estimate.meals) + u"     本月估算合计  " + money(estimate.total());
            if (report.totals.unreadableDays || report.totals.pendingDays) {
                lines << u"存在损坏或待下班记录，金额不完整。"_s;
            }
            summary->setText(lines.join(u'\n'));
        };
        for (auto* field : fields) {
            QObject::connect(field, &QSpinBox::valueChanged, page, refresh);
        }
        for (auto* field : { meal, hourly }) {
            QObject::connect(field, &QDoubleSpinBox::valueChanged, page, refresh);
        }
        QObject::connect(enabled, &QCheckBox::toggled, page, refresh);
        refresh();
        return page;
    }

    QWidget* leavePage(PersonalPlan& plan, const QDate month)
    {
        auto* page = new QWidget();
        auto* layout = new QVBoxLayout(page);
        hint(layout, u"按自然年手工管理，单位为分钟。用量按所选日期扣减，余额可以为负。不自动生成请假或变动调休。"_s);
        auto* row = new QHBoxLayout();
        auto* year = new QSpinBox();
        year->setRange(1, 9999);
        year->setSuffix(u" 年"_s);
        year->setValue(month.year());
        row->addWidget(year);
        row->addWidget(new QLabel(u"额度"_s));
        auto* quota = new QSpinBox();
        quota->setRange(0, 366 * 1440);
        quota->setSuffix(u" 分钟"_s);
        quota->setObjectName(u"leaveQuota"_s);
        row->addWidget(quota);
        layout->addLayout(row);
        auto* balance = hint(layout, { });
        balance->setObjectName(u"leaveBalance"_s);
        auto* table = tableFor(layout, { u"日期"_s, u"使用（分钟）"_s, u"事由"_s });
        auto* input = new QHBoxLayout();
        auto* date = dateBox(month);
        input->addWidget(date);
        auto* amount = new QSpinBox();
        amount->setRange(1, 14400);
        amount->setValue(480);
        amount->setSuffix(u" 分钟"_s);
        input->addWidget(amount);
        auto* reason = new QLineEdit();
        reason->setObjectName(u"leaveReason"_s);
        reason->setMaxLength(120);
        reason->setPlaceholderText(u"事由（必填）"_s);
        input->addWidget(reason, 1);
        layout->addLayout(input);
        auto* actions = new QHBoxLayout();
        auto* add = new QPushButton(u"登记使用"_s);
        add->setObjectName(u"useLeave"_s);
        auto* remove = new QPushButton(u"删除所选"_s);
        actions->addWidget(add);
        actions->addWidget(remove);
        layout->addLayout(actions);
        const auto refresh = [=, &plan] {
            const int y = year->value();
            const int used = plan.usedLeave(y);
            const int available = plan.allowances.value(y);
            const QSignalBlocker guard(quota);
            quota->setValue(available);
            balance->setText(u"已用 %1 · 剩余 %2"_s.arg(formatMinutes(used), formatMinutes(available - used)));
            table->setRowCount(0);
            for (int i = 0; i < plan.annualLeave.size(); ++i) {
                const auto& entry = plan.annualLeave.at(i);
                if (entry.date.year() != y) {
                    continue;
                }
                const int r = table->rowCount();
                table->insertRow(r);
                auto* item = new QTableWidgetItem(entry.date.toString(Qt::ISODate));
                item->setData(Qt::UserRole, i);
                table->setItem(r, 0, item);
                table->setItem(r, 1, new QTableWidgetItem(QString::number(entry.minutes)));
                table->setItem(r, 2, new QTableWidgetItem(entry.reason));
            }
            remove->setEnabled(false);
        };
        const auto selectYear = [=](const int y) {
            date->setDateRange(QDate(y, 1, 1), QDate(y, 12, 31));
            date->setDate(y == QDate::currentDate().year() ? QDate::currentDate() : QDate(y, 1, 1));
            refresh();
        };
        QObject::connect(quota, &QSpinBox::valueChanged, page, [=, &plan](const int value) {
            if (value) {
                plan.allowances[year->value()] = value;
            }
            else {
                plan.allowances.remove(year->value());
            }
            refresh();
        });
        QObject::connect(year, &QSpinBox::valueChanged, page, selectYear);
        QObject::connect(table, &QTableWidget::itemSelectionChanged, page, [=] {
            remove->setEnabled(!table->selectedItems().isEmpty());
        });
        QObject::connect(add, &QPushButton::clicked, page, [=, &plan] {
            if (reason->text().trimmed().isEmpty() || plan.annualLeave.size() >= 4096) {
                QMessageBox::warning(page, u"无法登记"_s, u"请填写事由，最多 4096 笔。"_s);
                return;
            }
            plan.annualLeave.append({ date->date(), amount->value(), reason->text().trimmed() });
            std::ranges::stable_sort(plan.annualLeave, { }, &TimeOffEntry::date);
            reason->clear();
            refresh();
        });
        QObject::connect(remove, &QPushButton::clicked, page, [=, &plan] {
            if (auto* item = table->item(table->currentRow(), 0)) {
                plan.annualLeave.removeAt(item->data(Qt::UserRole).toInt());
                refresh();
            }
        });
        selectYear(year->value());
        return page;
    }
} // namespace

bool WorkPolicyDialog::open(QWidget* parent, const QDate month)
{
    QSettings store;
    const auto original = loadGlobalSettings(store);
    if (original.requiresRepair || hasNewerStorageVersion(store)) {
        QMessageBox::warning(parent, u"无法编辑"_s, u"请先修复全局设置或更新程序。"_s);
        return false;
    }
    auto draft = original;
    const auto data = loadMonth(store, month, original.schedule);
    const auto report = AttendanceStatistics::buildMonthlyReport(month, data, original.monthlyRules());
    QDialog dialog(parent);
    dialog.resize(610, 490);
    dialog.setWindowTitle(u"个人规则 · %1"_s.arg(month.toString(u"yyyy-MM"_s)));
    auto* layout = new QVBoxLayout(&dialog);
    auto* tabs = new QTabWidget();
    auto* cycle = new CyclePage(original, month);
    tabs->addTab(cycle, u"周期排班"_s);
    tabs->addTab(payPage(draft.plan.pay, report), u"加班费估算"_s);
    tabs->addTab(leavePage(draft.plan, month), u"年假额度"_s);
    layout->addWidget(tabs, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(u"保存全部"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        draft.plan.cycle = cycle->value();
        if (!draft.plan.valid()) {
            QMessageBox::warning(&dialog, u"规则无效"_s, u"请检查排班起止日期和时薪。"_s);
            return;
        }
        if (loadGlobalSettings(store) != original || !saveGlobalSettings(store, draft)) {
            QMessageBox::warning(&dialog, u"保存失败"_s, u"设置已变化或存储不可写，请重新打开。"_s);
            return;
        }
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}
