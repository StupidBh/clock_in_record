#include "Widgets/AnomalyDialog.h"
#include "Attendance/AttendanceStatistics.h"
#include "Settings/TimeSettingDialog.h"
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace AttendanceSettings;

bool AnomalyDialog::open(QWidget* parent, const QDate month, const GlobalSettings& settings)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"漏卡与考勤异常中心 · %1"_s.arg(month.toString(u"yyyy-MM"_s)));
    dialog.resize(510, 400);
    auto* layout = new QVBoxLayout(&dialog);
    auto* row = new QHBoxLayout();
    row->addWidget(new QLabel(u"本月检查起点"_s));
    auto* first = new QDateEdit(month);
    first->setDateRange(month, month.addDays(month.daysInMonth() - 1));
    first->setCalendarPopup(true);
    first->setDisplayFormat(u"yyyy-MM-dd"_s);
    row->addWidget(first);
    auto* count = new QLabel();
    row->addWidget(count, 1);
    layout->addLayout(row);
    auto* list = new QListWidget();
    list->setObjectName(u"issueList"_s);
    list->setWordWrap(true);
    layout->addWidget(list, 1);
    auto* hint = new QLabel(u"漏卡仅检查今天之前的工作日。双击条目可核对、更正，不会自动补卡。"_s);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(u"关闭"_s);
    auto* edit = buttons->addButton(u"查看并修正"_s, QDialogButtonBox::ActionRole);
    edit->setObjectName(u"correctIssue"_s);
    layout->addWidget(buttons);
    bool changed = false;
    const auto refresh = [&]() {
        const auto data = loadRange(QSettings { }, month.addDays(-1), month.addMonths(1), settings.schedule);
        const auto problems =
            AttendanceStatistics::reviewMonth(data, first->date(), QDate::currentDate(), settings.plan.cycle).issues;
        list->clear();
        for (const auto& [date, reasons] : problems.asKeyValueRange()) {
            auto* item = new QListWidgetItem(date.toString(Qt::ISODate) + u"   " + reasons.join(u"；"_s), list);
            item->setData(Qt::UserRole, date);
        }
        count->setText(u"需核对 %1 天"_s.arg(problems.size()));
        edit->setEnabled(!problems.isEmpty());
        list->setCurrentRow(0);
    };
    const auto correct = [&]() {
        if (auto* item = list->currentItem()) {
            TimeSettingDialog editor(item->data(Qt::UserRole).toDate(), settings, &dialog);
            if (editor.exec() == QDialog::Accepted) {
                changed = true;
                refresh();
            }
        }
    };
    QObject::connect(list, &QListWidget::itemActivated, &dialog, correct);
    QObject::connect(edit, &QPushButton::clicked, &dialog, correct);
    QObject::connect(first, &QDateEdit::dateChanged, &dialog, refresh);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refresh();
    dialog.exec();
    return changed;
}
