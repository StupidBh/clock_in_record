#include "Widgets/AnnualStatisticsDialog.h"
#include "Widgets/ReportCharts.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceStatistics.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/MonthlyCsv.h"
#include <QComboBox>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QProgressBar>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using AttendanceFormatter::formatMinutes;

namespace {
    AnnualStatistics loadYear(const int year, const AttendanceSettings::GlobalSettings& settings)
    {
        const auto data =
            AttendanceSettings::loadRange(QSettings { }, QDate(year, 1, 1), QDate(year, 12, 31), settings.schedule);
        return AttendanceStatistics::buildAnnualReport(year, data, settings.monthlyRules());
    }

    void compare(QWidget* parent,
                 const int year,
                 const AnnualStatistics& annual,
                 const AttendanceSettings::GlobalSettings& settings)
    {
        QDialog dialog(parent);
        dialog.setWindowTitle(u"趋势对比 · %1 年"_s.arg(year));
        dialog.resize(730, 490);
        auto* layout = new QVBoxLayout(&dialog);
        auto* row = new QHBoxLayout();
        auto* period = new QComboBox();
        period->setObjectName(u"trendPeriod"_s);
        period->addItems({ u"月度"_s, u"季度"_s, u"年度（近五年）"_s });
        auto* metric = new QComboBox();
        metric->setObjectName(u"trendMetric"_s);
        metric->addItems({ u"加班"_s, u"实际工时"_s, u"缺口"_s, u"出勤天数"_s });
        row->addWidget(period);
        row->addWidget(metric);
        row->addStretch();
        layout->addLayout(row);
        auto* table = new QTableWidget(0, 6);
        table->setObjectName(u"comparison"_s);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setMinimumSectionSize(90);
        table->horizontalHeader()->setStretchLastSection(true);
        table->verticalHeader()->hide();
        table->setAlternatingRowColors(true);
        layout->addWidget(table, 1);
        auto* hint =
            new QLabel(u"变化为本期减对比期。— 表示无出勤；* 表示有待下班或损坏记录。未结束的期间仅比较已结算值。"_s);
        hint->setWordWrap(true);
        layout->addWidget(hint);
        QMap<int, AnnualStatistics> cache { { year, annual } };
        const auto stats = [&](const int y, const int start, const int length) {
            if (y < 1) {
                return MonthlyStatistics { };
            }
            if (!cache.contains(y)) {
                cache.insert(y, loadYear(y, settings));
            }
            const auto& months = cache.constFind(y)->months;
            return AttendanceStatistics::sumMonths(std::span(months).subspan(start, length));
        };
        const auto refresh = [&]() {
            const int mode = period->currentIndex();
            const bool years = mode == 2;
            const int length = years ? 12 : mode ? 3 : 1;
            const int count = years ? qMin(5, year) : 12 / length;
            table->setRowCount(count);
            table->setHorizontalHeaderLabels(
                { u"期间"_s, u"本期"_s, u"上期"_s, u"环比变化"_s, u"上年同期"_s, u"同比变化"_s });
            table->setColumnHidden(2, years);
            table->setColumnHidden(3, years);
            const auto value = [&](const MonthlyStatistics& s) {
                switch (metric->currentIndex()) {
                case 0 : return s.overtimeMinutes;
                case 1 : return s.actualWorkMinutes;
                case 2 : return s.missingWorkMinutes;
                default: return s.attendanceDays;
                }
            };
            const auto format = [&](const int amount) {
                return metric->currentIndex() == 3 ? u"%1 天"_s.arg(amount) : formatMinutes(amount);
            };
            const auto describe = [&](const MonthlyStatistics& s) {
                const auto text = s.attendanceDays ? format(value(s)) : u"—"_s;
                return s.pendingDays || s.unreadableDays ? text + u'*' : text;
            };
            for (int i = 0; i < count; ++i) {
                const int y = years ? year - count + 1 + i : year;
                const int start = years ? 0 : i * length;
                const auto current = stats(y, start, length);
                const auto previous = start ? stats(y, start - length, length) : stats(y - 1, 12 - length, length);
                const auto prior = stats(y - 1, start, length);
                const auto delta = [&](const MonthlyStatistics& other) {
                    if (!current.attendanceDays || !other.attendanceDays) {
                        return u"—"_s;
                    }
                    const auto amount = value(current) - value(other);
                    return amount > 0 ? u'+' + format(amount) : format(amount);
                };
                const auto label = years ? QString::number(y) : mode ? u"Q%1"_s.arg(i + 1) : u"%1月"_s.arg(i + 1);
                const QStringList cells { label,           describe(current), describe(previous),
                                          delta(previous), describe(prior),   delta(prior) };
                for (int col = 0; col < cells.size(); ++col) {
                    table->setItem(i, col, new QTableWidgetItem(cells[col]));
                }
            }
        };
        QObject::connect(period, &QComboBox::currentIndexChanged, &dialog, refresh);
        QObject::connect(metric, &QComboBox::currentIndexChanged, &dialog, refresh);
        refresh();
        dialog.exec();
    }
} // namespace

void AnnualStatisticsDialog::showYear(QWidget* parent,
                                      const int year,
                                      const AttendanceSettings::GlobalSettings& settings)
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
    auto* hint = new QLabel(u"趋势条按列缩放"_s);
    hint->setProperty("role", u"hint"_s);
    header->addWidget(hint);
    auto* charts = new QPushButton(u"图表与热力图"_s);
    charts->setObjectName(u"yearCharts"_s);
    header->addWidget(charts);
    QObject::connect(charts, &QPushButton::clicked, &dialog, [&] {
        ReportCharts::open(&dialog, QDate(selector->value(), 1, 1), settings, true);
    });
    auto* trends = new QPushButton(u"趋势对比"_s);
    trends->setObjectName(u"comparePeriods"_s);
    header->addWidget(trends);
    auto* save = new QPushButton(u"导出年度 CSV"_s);
    save->setObjectName(u"annualCsv"_s);
    header->addWidget(save);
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

    const auto addTrend = [&](const int row, const int column, const int minutes, const int peak) {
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
    AnnualStatistics annual;
    const auto rules = settings.monthlyRules();
    const auto refresh = [&](const int selectedYear) {
        annual = loadYear(selectedYear, settings);
        const auto& [months, total, peakWork, peakOvertime] = annual;
        const int unreadable = total.unreadableDays;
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
    QObject::connect(trends, &QPushButton::clicked, &dialog, [&]() {
        compare(&dialog, selector->value(), annual, settings);
    });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&]() {
        const int selected = selector->value();
        const auto csv = MonthlyCsv::renderAnnual(selected, annual, rules);
        QFileDialog picker(&dialog, u"导出年度统计"_s);
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setNameFilter(u"CSV 文件 (*.csv)"_s);
        picker.setDefaultSuffix(u"csv"_s);
        picker.selectFile(u"年度考勤-%1.csv"_s.arg(selected));
        if (picker.exec() == QDialog::Accepted) {
            QSaveFile file(picker.selectedFiles().first());
            if (!file.open(QIODevice::WriteOnly) || file.write(csv) != csv.size() || !file.commit()) {
                QMessageBox::warning(&dialog, u"导出失败"_s, file.errorString());
            }
        }
    });
    QObject::connect(selector, &QSpinBox::valueChanged, &dialog, refresh);
    refresh(year);
    dialog.exec();
}
