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

using namespace Qt::StringLiterals;
using AttendanceFormatter::formatMinutes;

using AttendanceTheme::setTone;

MonthlyStatisticsPanel::MonthlyStatisticsPanel(QWidget* parent) :
    QWidget(parent)
{
    setObjectName(u"statisticsGrid"_s);
    auto* layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setVerticalSpacing(AttendanceTheme::Gap);
    layout->setColumnStretch(1, 1);
    auto* header = new QHBoxLayout();
    auto* title = new QLabel(u"月度统计"_s);
    title->setObjectName(u"sectionTitleLabel"_s);
    header->addWidget(title);
    header->addSpacing(6);
    m_period = new QLabel();
    m_period->setObjectName(u"statisticsPeriodLabel"_s);
    header->addWidget(m_period);
    header->addStretch();
    auto* exportButton = new QPushButton();
    exportButton->setAccessibleName(u"导出 CSV"_s);
    exportButton->setToolTip(u"导出 CSV"_s);
    exportButton->setProperty("role", u"ghost"_s);
    AttendanceTheme::setButtonIcon(*exportButton, u"download");
    exportButton->setObjectName(u"exportMonthlyCsvButton"_s);
    connect(exportButton, &QPushButton::clicked, this, &MonthlyStatisticsPanel::exportRequested);
    header->addWidget(exportButton);
    layout->addLayout(header, 0, 0, 1, 2);
    const auto add = [&](int row, const QString& text, const QString& name) {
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
    m_actual = add(1, u"实际工时"_s, u"statsActual"_s);
    m_days = add(2, u"出勤 / 计入目标"_s, u"statsWorkDays"_s);
    m_total = add(3, u"总加班"_s, u"statsOvertime"_s);
    m_average = add(4, u"日均加班"_s, u"statsAverage"_s);
    m_missing = add(5, u"标准工时缺口"_s, u"statsMissingWork"_s);
    m_meals = add(6, u"餐补"_s, u"statsMeal"_s);
    m_target = add(7, u"本月加班目标"_s, u"statsTarget"_s);
    m_progress = new QProgressBar();
    m_progress->setObjectName(u"targetProgress"_s);
    m_progress->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_progress->setAccessibleName(u"本月加班目标进度"_s);
    layout->addWidget(m_progress, 8, 0, 1, 2);
    m_details = new QPushButton(u"抵扣明细"_s);
    m_details->setObjectName(u"offsetDetails"_s);
    m_details->setProperty("role", u"ghost"_s);
    layout->addWidget(m_details, 9, 0, 1, 2, Qt::AlignRight);
    connect(m_details, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, m_period->text() + u" · 抵扣明细", m_details->toolTip());
    });
    m_warning = new QLabel();
    m_warning->setObjectName(u"unreadableDatesLabel"_s);
    m_warning->setWordWrap(true);
    m_warning->setTextInteractionFlags(Qt::TextBrowserInteraction);
    layout->addWidget(m_warning, 10, 0, 1, 2);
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
    m_average->setText(avg ? formatMinutes(qRound(*avg)) : u"--"_s);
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
    if (target) {
        const int percent = stats.overtimeMinutes * 100 / target;
        m_progress->setValue(qMin(percent, 100));
        m_progress->setFormat(u"%1%"_s.arg(percent));
        m_progress->setToolTip(u"目标 %1"_s.arg(formatMinutes(target)));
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

void MonthlyStatisticsPanel::updateWarningLinks()
{
    QString markup = m_warningMarkup;
    m_warning->setText(markup.replace(u"@LINK@"_s, QApplication::palette().color(QPalette::Link).name()));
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
