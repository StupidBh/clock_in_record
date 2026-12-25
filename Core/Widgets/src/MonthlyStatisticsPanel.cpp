#include "Widgets/MonthlyStatisticsPanel.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include <QGridLayout>
#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>

using namespace Qt::StringLiterals;
using AttendanceFormatter::formatMinutes;

using AttendanceTheme::setTone;

namespace {
    QString formatAverageOvertime(const int minutes)
    {
        if (minutes < 60) {
            return formatMinutes(minutes);
        }
        return u"%1小时%2分钟"_s.arg(minutes / 60).arg(minutes % 60, 2, 10, u'0');
    }
} // namespace

MonthlyStatisticsPanel::MonthlyStatisticsPanel(QWidget* parent) :
    QWidget(parent)
{
    using namespace AttendanceTheme;
    setObjectName(u"inspectorPanel"_s);
    setAttribute(Qt::WA_StyledBackground);
    setMinimumWidth(280);
    setMaximumWidth(380);
    auto* container = new QVBoxLayout(this);
    container->setContentsMargins(1, Gap, 1, Gap);
    container->setSpacing(SmallGap);
    auto* header = new QHBoxLayout();
    header->setSpacing(AttendanceTheme::Gap);
    header->setContentsMargins(Margin, 0, Margin, 0);
    auto* title = new QLabel(u"月度统计"_s);
    title->setObjectName(u"sectionTitleLabel"_s);
    header->addWidget(title);
    m_period = new QLabel();
    m_period->setObjectName(u"statisticsPeriodLabel"_s);
    header->addWidget(m_period);
    header->addStretch();
    auto* exportButton = new QPushButton(u"导出"_s);
    exportButton->setAccessibleName(u"导出 CSV"_s);
    exportButton->setToolTip(u"导出 CSV"_s);
    exportButton->setProperty("role", u"ghost"_s);
    AttendanceTheme::setButtonIcon(*exportButton, u"download");
    exportButton->setObjectName(u"exportMonthlyCsvButton"_s);
    connect(exportButton, &QPushButton::clicked, this, &MonthlyStatisticsPanel::exportRequested);
    header->addWidget(exportButton);
    container->addLayout(header);
    auto* alerts = new QHBoxLayout();
    alerts->setContentsMargins(Margin, 0, Margin, 0);
    m_unreadableCount = new QLabel();
    m_unreadableCount->setObjectName(u"unreadableCount"_s);
    m_unreadableCount->setProperty("tone", u"error"_s);
    m_pendingCount = new QLabel();
    m_pendingCount->setObjectName(u"pendingCount"_s);
    m_pendingCount->setProperty("tone", u"warning"_s);
    alerts->addWidget(m_unreadableCount);
    alerts->addWidget(m_pendingCount);
    alerts->addStretch();
    container->addLayout(alerts);
    m_review = new QPushButton();
    m_review->setObjectName(u"reviewMonth"_s);
    m_review->setProperty("role", u"ghost"_s);
    connect(m_review, &QPushButton::clicked, this, &MonthlyStatisticsPanel::reviewRequested);
    container->addWidget(m_review);

    auto* scroll = new QScrollArea();
    scroll->setObjectName(u"inspectorScrollArea"_s);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    container->addWidget(scroll, 1);
    auto* body = new QWidget();
    body->setObjectName(u"statisticsGrid"_s);
    auto* layout = new QGridLayout(body);
    layout->setContentsMargins(Margin, SmallGap, Margin, Gap);
    layout->setVerticalSpacing(SmallGap);
    layout->setColumnStretch(1, 1);
    layout->setRowStretch(15, 1);
    scroll->setWidget(body);
    const auto divider = [layout](const int row) {
        auto* line = new QWidget();
        line->setObjectName(u"reportDivider"_s);
        line->setFixedHeight(1);
        layout->addWidget(line, row, 0, 1, 2);
    };
    const auto add = [&](const int row, const QString& text, const QString& name) {
        auto* label = new QLabel(text);
        label->setObjectName(name + u"Label");
        label->setProperty("statisticsRole", u"metric"_s);
        auto* value = new QLabel();
        value->setObjectName(name + u"ValueLabel");
        value->setProperty("statisticsRole", u"value"_s);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        layout->addWidget(label, row, 0);
        layout->addWidget(value, row, 1);
        return value;
    };
    divider(1);
    m_total = add(2, u"总加班"_s, u"statsOvertime"_s);
    m_total->setToolTip(u"按当前抵扣规则结算后的总加班，包含不计入日均目标的出勤。"_s);
    m_target = add(3, u"已结算目标"_s, u"statsTarget"_s);
    divider(7);
    m_actual = add(8, u"实际工时"_s, u"statsActual"_s);
    m_days = add(9, u"出勤 / 计入目标"_s, u"statsWorkDays"_s);
    m_average = add(10, u"日均加班"_s, u"statsAverage"_s);
    m_missing = add(11, u"标准工时缺口"_s, u"statsMissingWork"_s);
    m_meals = add(12, u"餐补"_s, u"statsMeal"_s);
    m_progress = new QProgressBar();
    m_progress->setObjectName(u"targetProgress"_s);
    m_progress->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_progress->setAccessibleName(u"本月加班目标进度"_s);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(8);
    layout->addWidget(m_progress, 4, 0, 1, 2);
    auto* progressSummary = new QHBoxLayout();
    m_targetTotal = new QLabel();
    m_targetTotal->setObjectName(u"targetTotal"_s);
    m_targetTotal->setProperty("statisticsRole", u"metric"_s);
    progressSummary->addWidget(m_targetTotal, 1);
    m_percent = new QLabel();
    m_percent->setObjectName(u"targetPercent"_s);
    progressSummary->addWidget(m_percent);
    layout->addLayout(progressSummary, 5, 0, 1, 2);
    m_plan = new QLabel();
    m_plan->setObjectName(u"monthOutlook"_s);
    m_plan->setWordWrap(true);
    layout->addWidget(m_plan, 6, 0, 1, 2);
    auto* planning = new QPushButton(u"月末规划"_s);
    planning->setObjectName(u"planMonth"_s);
    connect(planning, &QPushButton::clicked, this, &MonthlyStatisticsPanel::planningRequested);
    auto* actions = new QHBoxLayout();
    actions->setSpacing(SmallGap);
    auto* charts = new QPushButton(u"趋势"_s);
    charts->setObjectName(u"monthCharts"_s);
    charts->setProperty("role", u"ghost"_s);
    connect(charts, &QPushButton::clicked, this, &MonthlyStatisticsPanel::chartsRequested);
    actions->addWidget(planning);
    actions->addWidget(charts);
    m_details = new QPushButton(u"抵扣明细"_s);
    m_details->setObjectName(u"offsetDetails"_s);
    m_details->setProperty("role", u"ghost"_s);
    actions->addWidget(m_details);
    layout->addLayout(actions, 13, 0, 1, 2);
    connect(m_details, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, m_period->text() + u" · 抵扣明细", m_details->toolTip());
    });
    m_warning = new QLabel();
    m_warning->setObjectName(u"unreadableDatesLabel"_s);
    m_warning->setWordWrap(true);
    m_warning->setTextInteractionFlags(Qt::TextBrowserInteraction);
    layout->addWidget(m_warning, 14, 0, 1, 2);
    connect(m_warning, &QLabel::linkActivated, this, [this](const QString& text) {
        emit editRequested(QDate::fromString(text, Qt::ISODate));
    });
}

void MonthlyStatisticsPanel::setReport(const MonthlyReport& report)
{
    const auto& stats = report.totals;
    m_period->setText(u"%1年%2月"_s.arg(report.month.year()).arg(report.month.month()));
    m_days->setText(u"%1 / %2 天"_s.arg(stats.attendanceDays).arg(stats.workDays));
    m_actual->setText(formatMinutes(stats.actualWorkMinutes));
    m_total->setText(formatMinutes(stats.overtimeMinutes));
    const auto avg = stats.averageOvertimeMinutes();
    m_average->setText(avg ? formatAverageOvertime(static_cast<int>(*avg)) : u"--"_s);
    m_missing->setText(formatMinutes(stats.missingWorkMinutes));
    setTone(*m_missing, stats.missingWorkMinutes ? u"error"_s : u"neutral"_s);
    m_meals->setText(report.rules.mealEnabled ? u"%1次"_s.arg(stats.mealSubsidyCount) : u"未启用"_s);
    const int target = stats.workDays * report.rules.targetMinutesPerDay;
    const int delta = stats.overtimeMinutes - target;
    m_target->setText(!target      ? u"--"_s
                      : delta == 0 ? u"已达标"_s
                                   : (delta < 0 ? u"还差 "_s : u"超出 "_s) + formatMinutes(qAbs(delta)));
    setTone(*m_target, !target ? u"neutral"_s : delta < 0 ? u"warning"_s : u"positive"_s);
    m_progress->setVisible(target > 0);
    m_percent->setVisible(target > 0);
    if (target) {
        const int percent = stats.overtimeMinutes * 100 / target;
        m_targetTotal->setText(u"目标 %1"_s.arg(formatMinutes(target)));
        m_percent->setText(u"%1%"_s.arg(percent));
        m_progress->setValue(qMin(percent, 100));
        m_progress->setAccessibleDescription(m_targetTotal->text() + u"，已完成 " + m_percent->text());
    }
    else {
        m_targetTotal->setText(report.rules.targetMinutesPerDay ? u"暂无计入目标的出勤日"_s : u"未设置日均加班目标"_s);
    }
    m_details->setToolTip(u"原始加班：%1\n原始缺口：%2\n已抵扣：%3\n最终加班：%4\n剩余缺口：%5"_s.arg(
        formatMinutes(stats.overtimeMinutes + stats.offsetMinutes),
        formatMinutes(stats.missingWorkMinutes + stats.offsetMinutes),
        formatMinutes(stats.offsetMinutes),
        formatMinutes(stats.overtimeMinutes),
        formatMinutes(stats.missingWorkMinutes)));
    QStringList unreadable, pending;
    for (const auto& [date, day] : report.days.asKeyValueRange()) {
        const QString link = u"<a style=\"color:@LINK@\" href=\"%1\">%1</a>"_s.arg(date.toString(Qt::ISODate));
        if (!day) {
            unreadable << link;
        }
        else if (day->record.state == RecordState::Pending) {
            pending << link;
        }
    }
    m_unreadableCount->setText(u"无法读取 %1 天"_s.arg(unreadable.size()));
    m_unreadableCount->setVisible(!unreadable.isEmpty());
    m_pendingCount->setText(u"待下班 %1 天"_s.arg(pending.size()));
    m_pendingCount->setVisible(!pending.isEmpty());
    QStringList messages;
    if (!unreadable.isEmpty()) {
        messages << u"本月有 %1 条记录无法读取，统计仅包含可读记录。<br>%2"_s.arg(unreadable.size())
                        .arg(unreadable.join(u"、"));
    }
    if (!pending.isEmpty()) {
        messages << u"待下班，未计入合计：%1"_s.arg(pending.join(u"、"));
    }
    m_warningMarkup = messages.join(u"<br>");
    updateWarningLinks();
    m_warning->setVisible(!messages.isEmpty());
}

void MonthlyStatisticsPanel::setOutlook(const int issueDays,
                                        const int missingDays,
                                        const MonthPlan& plan,
                                        const bool reliable)
{
    m_review->setText(issueDays ? u"需核对 %1 天 · 漏卡 %2 天  ›"_s.arg(issueDays).arg(missingDays)
                                : u"查看考勤异常  ›"_s);
    m_review->setToolTip(u"按日期去重，包括历史漏卡、历史待下班、损坏、缺口、超时与班次冲突。"_s);
    m_plan->setText(!reliable ? u"数据不全，暂停月末规划"_s
                    : plan.departures.isEmpty()
                        ? u"本月无剩余目标工作日"_s
                        : u"预计月末目标 %1 · 剩余 %2 天，每天还需 %3"_s.arg(formatMinutes(plan.targetMinutes))
                              .arg(plan.departures.size())
                              .arg(formatMinutes(plan.perDay)));
}

void MonthlyStatisticsPanel::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (!m_warningMarkup.isEmpty() &&
        (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange ||
         event->type() == QEvent::StyleChange)) {
        updateWarningLinks();
    }
}

void MonthlyStatisticsPanel::updateWarningLinks()
{
    QString markup = m_warningMarkup;
    m_warning->setText(markup.replace(u"@LINK@"_s, QApplication::palette().color(QPalette::Link).name()));
}
