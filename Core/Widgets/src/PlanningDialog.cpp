#include "Widgets/PlanningDialog.h"
#include "Attendance/AttendanceFormatter.h"
#include <QCheckBox>
#include <QDateEdit>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace AttendanceFormatter;
using namespace AttendanceStatistics;

namespace {
    QTableWidget* makeTable(const QStringList& headers)
    {
        auto* table = new QTableWidget(0, static_cast<int>(headers.size()));
        table->setHorizontalHeaderLabels(headers);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->verticalHeader()->hide();
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setMinimumSectionSize(72);
        table->setAlternatingRowColors(true);
        table->horizontalHeader()->setStretchLastSection(true);
        return table;
    }

    void append(QTableWidget* table, const QStringList& cells)
    {
        const int row = table->rowCount();
        table->insertRow(row);
        for (int col = 0; col < cells.size(); ++col) {
            table->setItem(row, col, new QTableWidgetItem(cells[col]));
        }
    }
} // namespace

void PlanningDialog::open(QWidget* parent, QDate month, const AttendanceSettings::GlobalSettings& settings)
{
    const auto data = AttendanceSettings::loadMonth(QSettings { }, month, settings.schedule);
    auto report = buildMonthlyReport(month, data.records, data.corruptDates, settings.monthlyRules());
    const auto today = QDate::currentDate();
    const auto last = month.addDays(month.daysInMonth() - 1);
    QDialog dialog(parent);
    dialog.setWindowTitle(u"月末目标与下班模拟 · %1"_s.arg(month.toString(u"yyyy-MM"_s)));
    dialog.resize(710, 435);
    auto* layout = new QVBoxLayout(&dialog);
    auto* row = new QHBoxLayout();
    row->addWidget(new QLabel(u"日均加班目标"_s));
    auto* target = new QSpinBox();
    target->setRange(0, 1440);
    target->setValue(report.rules.targetMinutesPerDay);
    target->setSuffix(u" 分钟"_s);
    target->setObjectName(u"trialTarget"_s);
    row->addWidget(target);
    row->addWidget(new QLabel(u"仅试算，不修改设置或打卡"_s));
    row->addStretch();
    layout->addLayout(row);
    if (!data.corruptDates.isEmpty()) {
        layout->addWidget(new QLabel(u"有损坏记录，月度规划和合计暂停显示。"_s));
    }
    auto* tabs = new QTabWidget();
    layout->addWidget(tabs, 1);
    auto* planner = new QWidget();
    tabs->addTab(planner, u"月末规划"_s);
    auto* planLayout = new QVBoxLayout(planner);
    auto* summary = new QLabel();
    summary->setWordWrap(true);
    summary->setObjectName(u"planSummary"_s);
    planLayout->addWidget(summary);
    auto* days = makeTable({ u"剩余目标日"_s, u"上班"_s, u"均摊加班"_s, u"建议最早下班"_s });
    planLayout->addWidget(days, 1);
    auto* note = new QLabel(
        u"从今天起算，保留已完成的打卡。待下班沿用实际到达，其余目标工作日按排班或默认作息。"
        u"既往漏卡和未完成的历史班次不纳入规划。建议时间须同时满足标准时长。"_s);
    note->setWordWrap(true);
    planLayout->addWidget(note);
    const auto updatePlan = [&]() {
        days->setRowCount(0);
        if (!data.corruptDates.isEmpty()) {
            return;
        }
        const auto plan = planMonth(report, today, settings.schedule, settings.plan.cycle);
        QString text = u"已结算 %1 · 月末目标 %2 · 还需 %3（含必要抵扣） · 剩余 %4 天"_s
                           .arg(formatMinutes(report.totals.overtimeMinutes),
                                formatMinutes(plan.targetMinutes),
                                formatMinutes(plan.neededMinutes))
                           .arg(plan.departures.size());
        if (plan.departures.isEmpty()) {
            text += u"\n本月无剩余目标工作日。";
        }
        summary->setText(text);
        for (const auto& [date, departure] : plan.departures.asKeyValueRange()) {
            const auto day = data.records.value(date);
            const auto arrival =
                day.state == RecordState::Pending
                    ? day.arrivalTime
                    : AttendanceRecords::planned(date, settings.schedule, settings.plan.cycle).arrivalTime;
            append(days,
                   { date.toString(Qt::ISODate),
                     arrival.toString(u"HH:mm"_s),
                     formatMinutes(plan.perDay),
                     departure ? forecastTime(departure) : u"24 小时内不可达"_s });
        }
    };

    auto* simulation = new QWidget();
    tabs->addTab(simulation, u"下班时间模拟"_s);
    auto* simulationLayout = new QVBoxLayout(simulation);
    auto* input = new QHBoxLayout();
    auto* date = new QDateEdit();
    date->setCalendarPopup(true);
    date->setDisplayFormat(u"yyyy-MM-dd"_s);
    date->setDateRange(month, last);
    date->setDate(today >= month && today <= last ? today : month);
    auto* time = new QTimeEdit(settings.schedule.workEndTime);
    time->setObjectName(u"trialDeparture"_s);
    time->setDisplayFormat(u"HH:mm"_s);
    auto* overnight = new QCheckBox(u"次日"_s);
    input->addWidget(date);
    input->addWidget(new QLabel(u"下班"_s));
    input->addWidget(time);
    input->addWidget(overnight);
    input->addStretch();
    simulationLayout->addLayout(input);
    auto* info = new QLabel();
    info->setWordWrap(true);
    simulationLayout->addWidget(info);
    auto* scenarios =
        makeTable({ u"下班时间"_s, u"实际工时"_s, u"原始加班"_s, u"餐补"_s, u"月加班"_s, u"月均"_s, u"目标差额"_s });
    scenarios->setObjectName(u"scenarios"_s);
    simulationLayout->addWidget(scenarios, 1);
    const auto updateSimulation = [&]() {
        const auto selected = date->date();
        const auto existing = data.records.constFind(selected);
        const auto shift = AttendanceRecords::planned(selected,
                                                      settings.schedule,
                                                      settings.plan.cycle,
                                                      existing == data.records.cend() ? nullptr : &*existing);
        const auto arrival = shift.state == RecordState::Marker ? shift.schedule.workStartTime : shift.arrivalTime;
        info->setText(
            u"到达 %1。替换当天试算，每隔 30 分钟比较；不含其他待下班或计划打卡。"_s.arg(arrival.toString(u"HH:mm"_s)));
        scenarios->setRowCount(0);
        const int base = time->time().msecsSinceStartOfDay() / 60000 + (overnight->isChecked() ? 1440 : 0);
        for (int delta : { 0, 30, 60, 90 }) {
            const int departure = base + delta;
            const auto trial = simulate(report, selected, settings.schedule, departure, settings.plan.cycle);
            if (!trial) {
                append(scenarios, { departure < 2880 ? forecastTime(departure) : u"超范围"_s, u"不可用"_s });
                continue;
            }
            const auto& [day, totals] = *trial;
            const auto average = totals.averageOvertimeMinutes();
            const bool reliable = data.corruptDates.isEmpty();
            const auto meal = day.countsMeal ? u"是"_s : u"否"_s;
            const auto difference = totals.targetDifference(report.rules.targetMinutesPerDay);
            append(scenarios,
                   { forecastTime(departure),
                     formatMinutes(day.rawWork.actualWorkMinutes),
                     formatMinutes(day.rawWork.overtimeMinutes),
                     report.rules.mealEnabled ? meal : u"关闭"_s,
                     reliable ? formatMinutes(totals.overtimeMinutes) : u"—"_s,
                     reliable && average ? formatMinutes(qRound(*average)) : u"—"_s,
                     reliable && average && target->value() ? formatMinutes(difference) : u"—"_s });
        }
    };
    QObject::connect(date, &QDateEdit::dateChanged, &dialog, updateSimulation);
    QObject::connect(time, &QTimeEdit::timeChanged, &dialog, updateSimulation);
    QObject::connect(overnight, &QCheckBox::toggled, &dialog, updateSimulation);
    QObject::connect(target, &QSpinBox::valueChanged, &dialog, [&](int value) {
        report.rules.targetMinutesPerDay = value;
        updatePlan();
        updateSimulation();
    });
    updatePlan();
    updateSimulation();
    dialog.exec();
}
