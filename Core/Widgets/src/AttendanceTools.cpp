#include "Widgets/AttendanceTools.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <array>

using namespace Qt::StringLiterals;
using AttendanceFormatter::formatMinutes;

bool AttendanceTools::editRange(QWidget* parent, QDate month, const WorkSchedule& schedule)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"批量编辑"_s);
    auto* form = new QFormLayout(&dialog);
    const auto dateEditor = [&](QDate value, const QString& label) {
        auto* date = new QDateEdit(value);
        date->setDateRange(month, month.addDays(month.daysInMonth() - 1));
        date->setCalendarPopup(true);
        date->setDisplayFormat(u"yyyy-MM-dd"_s);
        form->addRow(label, date);
        return date;
    };
    auto* first = dateEditor(month, u"开始日期"_s);
    auto* last = dateEditor(month.addDays(month.daysInMonth() - 1), u"结束日期"_s);
    auto* weekdays = new QCheckBox(u"仅周一至周五"_s);
    weekdays->setChecked(true);
    form->addRow(weekdays);
    auto* mode = new QComboBox();
    mode->setObjectName(u"batchMode"_s);
    mode->addItems({ u"补录空白日期"_s, u"修改已有完整打卡时间"_s, u"标注空白日期"_s });
    form->addRow(u"操作"_s, mode);
    auto* type = new QComboBox();
    for (auto value : { DayType::Workday, DayType::Rest, DayType::Holiday, DayType::Leave }) {
        type->addItem(AttendanceFormatter::dayTypeName(value), static_cast<int>(value));
    }
    form->addRow(u"日期类型"_s, type);
    type->setEnabled(false);
    auto* start = new QTimeEdit(schedule.workStartTime);
    auto* end = new QTimeEdit(schedule.workEndTime);
    start->setDisplayFormat(u"HH:mm"_s);
    end->setDisplayFormat(u"HH:mm"_s);
    auto* next = new QCheckBox(u"次日离开"_s);
    form->addRow(u"到达"_s, start);
    form->addRow(u"离开"_s, end);
    form->addRow(next);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [=](int index) {
        type->setEnabled(index == 2);
        start->setEnabled(index != 2);
        end->setEnabled(index != 2);
        next->setEnabled(index != 2);
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(u"预览"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        QSettings store;
        const bool overwrite = mode->currentIndex() == 1;
        QMap<QDate, AttendanceRecord> changes;
        QStringList dates;
        for (QDate date = first->date(); date <= last->date(); date = date.addDays(1)) {
            if (weekdays->isChecked() && isWeekend(date)) {
                continue;
            }
            auto existing = AttendanceSettings::loadRecord(store, date, schedule);
            if (overwrite ? (!existing || existing->state != RecordState::Complete)
                          : (existing || existing.error() != AttendanceSettings::RecordReadError::Missing)) {
                continue;
            }
            auto record = existing.value_or(AttendanceSettings::createRecord(date, schedule));
            if (mode->currentIndex() == 2) {
                AttendanceSettings::setDayType(record, date, static_cast<DayType>(type->currentData().toInt()));
                record.state = RecordState::Marker;
                record.arrivalTime = { };
                record.departureTime = { };
            }
            else {
                record.arrivalTime = start->time();
                record.departureTime = end->time();
                record.nextDay = next->isChecked();
                if (!WorkTimeCalculator::hasValidAttendanceRange(record)) {
                    QMessageBox::warning(&dialog, u"时间无效"_s, u"每班须在 1 分钟至 24 小时之间。"_s);
                    return;
                }
            }
            changes.insert(date, record);
            dates << QString::number(date.day());
        }
        if (changes.isEmpty()) {
            QMessageBox::information(&dialog, u"批量编辑"_s, u"所选范围没有符合条件的日期。"_s);
            return;
        }
        const auto preview =
            u"%1：%2，共 %3 天。\n%4：%5 日\n确认写入？"_s
                .arg(mode->currentText(),
                     mode->currentIndex() == 2
                         ? type->currentText()
                         : start->text() + u" 至 " + AttendanceFormatter::departureText(changes.first()))
                .arg(changes.size())
                .arg(month.toString(u"yyyy-MM"_s), dates.join(u"、"));
        if (QMessageBox::question(&dialog,
                                  u"确认批量编辑"_s,
                                  preview,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        int written = 0;
        for (const auto& [date, record] : std::as_const(changes).asKeyValueRange()) {
            if (!AttendanceSettings::saveRecord(store, date, record)) {
                QMessageBox::warning(
                    &dialog,
                    u"写入中止"_s,
                    u"%1 写入失败。此前已保存 %2 天，后续日期未修改。"_s.arg(date.toString(Qt::ISODate)).arg(written));
                break;
            }
            ++written;
        }
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}

void AttendanceTools::showYear(QWidget* parent, int year, const AttendanceSettings::GlobalSettings& settings)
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
        std::array<MonthlyStatistics, 12> months;
        MonthlyStatistics total;
        int unreadable = 0;
        int peakWork = 0;
        int peakOvertime = 0;
        for (int month = 1; month <= 12; ++month) {
            const QDate first(selectedYear, month, 1);
            const auto data = AttendanceSettings::loadMonth(store, first, settings.schedule);
            const auto stats =
                MonthlyStatisticsCalculator::buildReport(first, data.records, data.corruptDates, rules).totals;
            unreadable += static_cast<int>(data.corruptDates.size());
            total.pendingDays += stats.pendingDays;
            total.attendanceDays += stats.attendanceDays;
            total.actualWorkMinutes += stats.actualWorkMinutes;
            total.overtimeMinutes += stats.overtimeMinutes;
            total.missingWorkMinutes += stats.missingWorkMinutes;
            total.mealSubsidyCount += stats.mealSubsidyCount;
            months[month - 1] = stats;
            peakWork = qMax(peakWork, stats.actualWorkMinutes);
            peakOvertime = qMax(peakOvertime, stats.overtimeMinutes);
        }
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
