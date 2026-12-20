#include "Widgets/AnomalyDialog.h"
#include "Attendance/WorkTimeCalculator.h"
#include "Settings/TimeSettingDialog.h"
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace AttendanceSettings;

QMap<QDate, QStringList>
    AnomalyDialog::issues(const RecordRange& data, QDate first, QDate today, const ShiftCycle& cycle)
{
    QMap<QDate, QStringList> result;
    QSet<QDate> dates;
    const auto last = first.addDays(first.daysInMonth() - first.day());
    for (auto date = first; date.isValid() && date <= last; date = date.addDays(1)) {
        dates.insert(date);
        const auto record = data.records.constFind(date);
        if (data.corruptDates.contains(date)) {
            result[date] << u"记录损坏"_s;
        }
        else if (record == data.records.cend() || record->state == RecordState::Marker) {
            const auto type =
                AttendanceRecords::planned(date, { }, cycle, record == data.records.cend() ? nullptr : &*record)
                    .dayType;
            if (date < today && isWorkday(date, type)) {
                result[date] << u"漏卡：工作日没有打卡"_s;
            }
        }
        else if (record->state == RecordState::Pending) {
            if (date < today) {
                result[date] << u"待下班（请核对跨日班次）"_s;
            }
        }
        else {
            const auto work = WorkTimeCalculator::calculateWorkTimeResult(*record);
            if (work.actualWorkMinutes > 720) {
                result[date] << u"工时超过 12 小时"_s;
            }
            if (work.missingWorkMinutes) {
                result[date] << u"抵扣前缺口 %1 分钟"_s.arg(work.missingWorkMinutes);
            }
        }
    }
    for (const auto& overlap : AttendanceStatistics::shiftOverlaps(data.records, dates)) {
        const auto previous = overlap.date.addDays(-1);
        for (const auto date : { previous, overlap.date }) {
            if (dates.contains(date)) {
                const auto other = date == previous ? overlap.date : previous;
                result[date] << (overlap.pending ? u"与 %1 班次可能重叠"_s : u"与 %1 班次重叠"_s)
                                    .arg(other.toString(Qt::ISODate));
                result[date].removeDuplicates();
            }
        }
    }
    return result;
}

bool AnomalyDialog::open(QWidget* parent, QDate month, const GlobalSettings& settings)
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
        const auto problems = issues(data, first->date(), QDate::currentDate(), settings.plan.cycle);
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
