#include "Widgets/AnnualStatisticsDialog.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceStatistics.h"
#include "Attendance/AttendanceFormatter.h"
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QProgressBar>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using AttendanceFormatter::formatMinutes;

void AnnualStatisticsDialog::showYear(QWidget* parent, int year, const AttendanceSettings::GlobalSettings& settings)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"年度统计"_s);
    using namespace AttendanceTheme;
    dialog.resize(840, 560);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(Margin, SectionGap, Margin, SectionGap);
    layout->setSpacing(SectionGap);
    auto* header = new QHBoxLayout();
    auto* title = new QLabel(u"年度统计"_s);
    title->setObjectName(u"sectionTitleLabel"_s);
    header->addWidget(title);
    auto* selector = new QSpinBox();
    selector->setObjectName(u"annualYear"_s);
    selector->setAccessibleName(u"统计年份"_s);
    selector->setRange(1, 9999);
    selector->setSuffix(u" 年"_s);
    selector->setKeyboardTracking(false);
    selector->setValue(year);
    header->addWidget(selector);
    header->addStretch();
    auto* hint = new QLabel(u"趋势条按各列月度最高值缩放"_s);
    hint->setProperty("role", u"hint"_s);
    header->addWidget(hint);
    layout->addLayout(header);
    auto* summary = new QLabel();
    summary->setObjectName(u"annualSummary"_s);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* alert = new QLabel();
    alert->setObjectName(u"annualAlert"_s);
    alert->setWordWrap(true);
    layout->addWidget(alert);
    auto* table = new QTableWidget(12, 8);
    table->setObjectName(u"annualTable"_s);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    table->setHorizontalHeaderLabels(
        { u"月份"_s, u"出勤"_s, u"实际工时"_s, u"加班"_s, u"缺口"_s, u"餐补"_s, u"工时趋势"_s, u"加班趋势"_s });
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setMinimumSectionSize(58);
    table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Stretch);
    table->verticalHeader()->setMinimumSectionSize(28);
    table->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    layout->addWidget(table, 1);

    const auto addTrend = [&](int row, int column, int minutes, int peak) {
        auto* cell = new QWidget();
        auto* container = new QHBoxLayout(cell);
        container->setContentsMargins(Gap, 0, Gap, 0);
        auto* bar = new QProgressBar();
        bar->setObjectName(column == 6 ? u"workTrend"_s : u"overtimeTrend"_s);
        bar->setAccessibleName(u"%1月%2"_s.arg(row + 1).arg(table->horizontalHeaderItem(column)->text()));
        bar->setToolTip(formatMinutes(minutes));
        bar->setTextVisible(false);
        bar->setFixedHeight(Gap);
        bar->setRange(0, qMax(1, peak));
        bar->setValue(minutes);
        container->addWidget(bar);
        table->setCellWidget(row, column, cell);
    };
    const auto refresh = [&](int selectedYear) {
        QSettings store;
        const auto rules = settings.monthlyRules();
        const auto data = AttendanceSettings::loadRange(store,
                                                        QDate(selectedYear, 1, 1),
                                                        QDate(selectedYear, 12, 31),
                                                        settings.schedule);
        const auto annual =
            AttendanceStatistics::buildAnnualReport(selectedYear, data.records, data.corruptDates, rules);
        const auto& [months, total, unreadable, peakWork, peakOvertime] = annual;
        for (int row = 0; row < 12; ++row) {
            const auto& stats = months[row];
            const QStringList cells { u"%1月"_s.arg(row + 1),
                                      QString::number(stats.attendanceDays),
                                      formatMinutes(stats.actualWorkMinutes),
                                      formatMinutes(stats.overtimeMinutes),
                                      formatMinutes(stats.missingWorkMinutes),
                                      rules.mealEnabled ? QString::number(stats.mealSubsidyCount) : u"—"_s };
            for (int col = 0; col < cells.size(); ++col) {
                const bool empty = col > 0 && !stats.attendanceDays;
                auto* item = new QTableWidgetItem(empty ? u"—"_s : cells[col]);
                item->setTextAlignment(Qt::AlignCenter);
                table->setItem(row, col, item);
            }
            addTrend(row, 6, stats.actualWorkMinutes, peakWork);
            addTrend(row, 7, stats.overtimeMinutes, peakOvertime);
        }
        summary->setText(u"全年出勤 %1 天    实际 %2    加班 %3    缺口 %4    餐补 %5"_s.arg(total.attendanceDays)
                             .arg(formatMinutes(total.actualWorkMinutes),
                                  formatMinutes(total.overtimeMinutes),
                                  formatMinutes(total.missingWorkMinutes),
                                  rules.mealEnabled ? QString::number(total.mealSubsidyCount) + u" 次" : u"未启用"_s));
        QStringList alerts;
        if (unreadable) {
            alerts << u"无法读取 %1 天"_s.arg(unreadable);
        }
        if (total.pendingDays) {
            alerts << u"待下班 %1 天"_s.arg(total.pendingDays);
        }
        setTone(*alert, unreadable ? u"error" : u"warning");
        alert->setText(alerts.join(u"，"_s) + u"，未计入合计");
        alert->setVisible(!alerts.isEmpty());
    };
    QObject::connect(selector, &QSpinBox::valueChanged, &dialog, refresh);
    refresh(year);
    dialog.exec();
}
