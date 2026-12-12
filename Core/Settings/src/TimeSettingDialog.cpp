#include "Settings/TimeSettingDialog.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include "Settings/AttendanceSettings.h"
#include "Widgets/CollapsibleGroupBox.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QStringList>
#include <QStringView>
#include <QTimeEdit>
#include <QVariant>

#include <array>

using namespace Qt::StringLiterals;
using AttendanceTheme::setTone;

namespace {
    QWidget* createScheduleDetails(const WorkSchedule& schedule)
    {
        const auto timeRange = [](QTime start, QTime end) {
            return u"%1–%2"_s.arg(start.toString(u"HH:mm"_s), end.toString(u"HH:mm"_s));
        };
        auto* const group =
            new CollapsibleGroupBox(u"本日标准时段　%1"_s.arg(timeRange(schedule.workStartTime, schedule.workEndTime)));
        group->setObjectName(u"scheduleDetails"_s);
        auto* const details = new QVBoxLayout();
        details->setContentsMargins(8, 0, 0, 0);
        details->addWidget(new QLabel(u"午休　%1"_s.arg(timeRange(schedule.lunchBreakStart, schedule.lunchBreakEnd))));
        details->addWidget(
            new QLabel(u"晚休　%1"_s.arg(timeRange(schedule.dinnerBreakStart, schedule.dinnerBreakEnd))));
        group->setContentLayout(details);
        return group;
    }

    QLabel* addResultMetric(QGridLayout& layout, const QStringView label, const int row, const int pair)
    {
        const int firstColumn = pair * 2;
        auto* const metricLabel = new QLabel(label.toString());
        metricLabel->setProperty("resultRole", u"metric"_s);
        auto* const valueLabel = new QLabel();
        valueLabel->setProperty("resultRole", u"value"_s);
        layout.addWidget(metricLabel, row, firstColumn);
        layout.addWidget(valueLabel, row, firstColumn + 1);
        return valueLabel;
    }

} // namespace

TimeSettingDialog::TimeSettingDialog(const QDate& date, QWidget* parent) :
    TimeSettingDialog(date, AttendanceSettings::loadGlobalSettings(QSettings { }), parent)
{
}

TimeSettingDialog::TimeSettingDialog(const QDate& date,
                                     const AttendanceSettings::GlobalSettings& globalSettings,
                                     QWidget* parent) :
    QDialog(parent),
    m_date(date),
    m_schedule(globalSettings.schedule),
    m_rules { globalSettings.mealSubsidyEnabled,
              globalSettings.overtimeOffsetsMissingWork,
              globalSettings.targetOvertimeMinutes }
{
    setWindowTitle(u"考勤记录 - %1"_s.arg(date.toString(u"yyyy-MM-dd"_s)));
    setModal(true);
    setMinimumSize(420, 400);
    resize(510, 570);

    setupUi();
}

AttendanceRecord TimeSettingDialog::record() const
{
    AttendanceRecord record;
    record.needAverageCal = m_needAverageCalCheckBox->isChecked();
    record.allWorkIsOvertime = m_allWorkIsOvertimeCheckBox->isChecked();
    record.dayType = static_cast<DayType>(m_dayType->currentIndex());
    record.state = static_cast<RecordState>(m_state->currentIndex());
    record.nextDay = record.state == RecordState::Complete && m_nextDay->isChecked();
    record.arrivalTime = record.state == RecordState::Marker ? QTime() : m_arrivalTimeEdit->time();
    record.departureTime = record.state == RecordState::Complete ? m_departureTimeEdit->time() : QTime();

    record.schedule = m_schedule;
    return record;
}

void TimeSettingDialog::calculateWorkTime() const
{
    const AttendanceRecord currentRecord = record();
    const std::array metricLabels {
        m_actualWorkValueLabel,
        m_standardWorkValueLabel,
        m_breakValueLabel,
        m_overtimeValueLabel,
    };

    const auto clearMetrics = [&metricLabels]() {
        for (QLabel* const label : metricLabels) {
            label->setText(u"--"_s);
        }
    };

    const bool complete = currentRecord.state == RecordState::Complete;
    const bool marker = currentRecord.state == RecordState::Marker;
    m_state->setEnabled(currentRecord.dayType != DayType::Leave);
    m_nextDay->setEnabled(complete);
    m_arrivalTimeEdit->setEnabled(!marker);
    m_departureTimeEdit->setEnabled(complete);
    m_needAverageCalCheckBox->setEnabled(!marker);
    m_allWorkIsOvertimeCheckBox->setVisible(!marker && !isWorkday(m_date, currentRecord.dayType));
    m_forecast->clear();
    if (!complete) {
        clearMetrics();
        m_resultLabel->setText(marker ? AttendanceFormatter::dayTypeName(currentRecord.dayType) : u"待下班"_s);
        setTone(*m_resultLabel, u"neutral");
        m_resultDetailLabel->setText(marker && currentRecord.dayType == DayType::Automatic ? u"请选择日期类型"_s
                                                                                           : u"未计入出勤和月度合计"_s);
        m_resultDetailLabel->show();
        return;
    }
    if (!WorkTimeCalculator::hasValidAttendanceRange(currentRecord)) {
        m_resultLabel->setText(u"时间范围无效"_s);
        m_resultDetailLabel->setText(u"离开时间须晚于到达，跨天请选次日，最长 24 小时"_s);
        m_resultDetailLabel->setVisible(true);
        setTone(*m_resultLabel, u"warning");
        clearMetrics();
        return;
    }
    if (!WorkTimeCalculator::hasValidSchedule(currentRecord.schedule)) {
        m_resultLabel->setText(u"作息配置无效"_s);
        m_resultDetailLabel->setText(u"请检查全局工作时间设置"_s);
        m_resultDetailLabel->setVisible(true);
        setTone(*m_resultLabel, u"warning");
        clearMetrics();
        return;
    }

    WorkTimeResult result = WorkTimeCalculator::calculateWorkTimeResult(currentRecord);
    result = WorkTimeCalculator::applyOvertimeOffset(result, m_rules.offsetEnabled);
    const auto forecast = MonthlyStatisticsCalculator::forecast(currentRecord, m_otherDays, m_rules);
    QStringList guidance;
    if (!currentRecord.allWorkIsOvertime) {
        guidance << u"满标准时长 %1"_s.arg(AttendanceFormatter::forecastTime(forecast.standard));
    }
    if (m_rules.mealEnabled) {
        guidance << u"餐补 %1"_s.arg(m_schedule.mealSubsidyTime.toString(u"HH:mm"_s));
    }
    if (m_rules.targetMinutesPerDay > 0) {
        guidance << u"当日目标 %1"_s.arg(AttendanceFormatter::forecastTime(forecast.dailyTarget));
        if (forecast.projectedAverage) {
            guidance << u"月均达标 %1"_s.arg(AttendanceFormatter::forecastTime(forecast.monthlyTarget));
        }
    }
    if (forecast.projectedAverage) {
        guidance << u"按所填离开时间，预计月日均加班 %1"_s.arg(
            AttendanceFormatter::formatMinutes(qRound(*forecast.projectedAverage)));
    }
    if (m_incompleteMonth) {
        guidance << u"仅含可读记录"_s;
    }
    m_forecast->setText(guidance.join(u"  ·  "_s));
    m_actualWorkValueLabel->setText(AttendanceFormatter::formatMinutes(result.actualWorkMinutes));
    m_standardWorkValueLabel->setText(AttendanceFormatter::formatMinutes(result.standardWorkMinutes));
    m_breakValueLabel->setText(AttendanceFormatter::formatMinutes(result.totalBreakMinutes));
    m_overtimeValueLabel->setText(AttendanceFormatter::formatMinutes(result.overtimeMinutes));

    if (result.missingWorkMinutes > 0) {
        m_resultLabel->setText(u"缺少标准工时 %1"_s.arg(AttendanceFormatter::formatMinutes(result.missingWorkMinutes)));
        setTone(*m_resultLabel, u"warning");
    }
    else if (result.overtimeMinutes > 0) {
        m_resultLabel->setText(u"加班 %1"_s.arg(AttendanceFormatter::formatMinutes(result.overtimeMinutes)));
        setTone(*m_resultLabel, u"positive");
    }
    else {
        m_resultLabel->setText(u"今日工时达标"_s);
        setTone(*m_resultLabel, u"positive");
    }

    QStringList details;
    if (result.lateMinutes > 0) {
        details.append(u"迟到 %1"_s.arg(AttendanceFormatter::formatMinutes(result.lateMinutes)));
    }
    if (result.earlyLeaveMinutes > 0) {
        details.append(u"早退 %1"_s.arg(AttendanceFormatter::formatMinutes(result.earlyLeaveMinutes)));
    }
    if (!currentRecord.needAverageCal) {
        details.append(u"不计入月度加班目标"_s);
    }
    m_resultDetailLabel->setText(details.join(u" · "_s));
    m_resultDetailLabel->setVisible(!details.isEmpty());
}

void TimeSettingDialog::saveAndClose()
{
    const AttendanceRecord currentRecord = record();
    if (currentRecord.state == RecordState::Marker && currentRecord.dayType == DayType::Automatic) {
        QMessageBox::warning(this, u"日期类型"_s, u"仅标注日期时请选择具体类型。"_s);
        return;
    }
    const bool removePunches = m_hasAttendance && currentRecord.state == RecordState::Marker;
    const bool removeDeparture = !m_savedDeparture.isEmpty() && currentRecord.state == RecordState::Pending;
    if (removePunches || removeDeparture) {
        const auto message = removePunches ? u"保存后将清除原打卡时间，仅保留日期标注。"_s
                                           : u"保存后将清除原离开时间（%1），记录改为待下班。"_s.arg(m_savedDeparture);
        QMessageBox confirm(QMessageBox::Warning, u"确认清除打卡时间"_s, message, QMessageBox::NoButton, this);
        auto* clear = confirm.addButton(u"清除并保存"_s, QMessageBox::DestructiveRole);
        auto* cancel = confirm.addButton(u"取消"_s, QMessageBox::RejectRole);
        confirm.setDefaultButton(cancel);
        confirm.setEscapeButton(cancel);
        confirm.exec();
        if (confirm.clickedButton() != clear) {
            return;
        }
    }
    if (currentRecord.state == RecordState::Complete && !WorkTimeCalculator::hasValidAttendanceRange(currentRecord)) {
        QMessageBox::warning(this, u"时间无效"_s, u"离开时间须晚于到达，跨天请选次日，最长 24 小时。"_s);
        return;
    }
    if (!WorkTimeCalculator::hasValidSchedule(currentRecord.schedule)) {
        QMessageBox::warning(this, u"作息无效"_s, u"该日期使用的作息配置无效，请检查全局设置。"_s);
        return;
    }

    if (!saveRecord()) {
        QMessageBox::warning(this, u"保存失败"_s, u"考勤记录无法保存，请检查设置存储权限。"_s);
        return;
    }

    accept();
}

void TimeSettingDialog::deleteAndClose()
{
    const auto response = QMessageBox::question(this,
                                                u"确认删除"_s,
                                                u"确定要删除 %1 的考勤记录吗？"_s.arg(m_date.toString(u"yyyy-MM-dd"_s)),
                                                QMessageBox::Yes | QMessageBox::No,
                                                QMessageBox::No);
    if (response != QMessageBox::Yes) {
        return;
    }

    QSettings settings;
    if (!AttendanceSettings::removeRecord(settings, m_date)) {
        QMessageBox::warning(this, u"删除失败"_s, u"考勤记录无法删除，请检查设置存储权限。"_s);
        return;
    }

    accept();
}

void TimeSettingDialog::setupUi()
{
    auto* const mainLayout = new QVBoxLayout(this);
    mainLayout->setSizeConstraints(QLayout::SetDefaultConstraint, QLayout::SetMinimumSize);
    mainLayout->setContentsMargins(18, 16, 18, 16);
    mainLayout->setSpacing(7);

    auto* const dateLabel =
        new QLabel(QLocale(QLocale::Chinese, QLocale::China).toString(m_date, u"yyyy年M月d日 dddd"_s));
    dateLabel->setObjectName(u"dialogDateLabel"_s);
    mainLayout->addWidget(dateLabel);
    auto* mode = new QHBoxLayout();
    m_dayType = new QComboBox();
    m_dayType->setObjectName(u"dayType"_s);
    for (auto type : { DayType::Automatic, DayType::Workday, DayType::Rest, DayType::Holiday, DayType::Leave }) {
        m_dayType->addItem(AttendanceFormatter::dayTypeName(type));
    }
    m_state = new QComboBox();
    m_state->setObjectName(u"recordState"_s);
    m_state->addItems({ u"完整打卡"_s, u"仅上班"_s, u"仅标注日期"_s });
    auto* dayLabel = new QLabel(u"日期类型"_s);
    dayLabel->setBuddy(m_dayType);
    mode->addWidget(dayLabel);
    m_state->setAccessibleName(u"记录状态"_s);
    mode->addWidget(m_dayType, 1);
    mode->addWidget(m_state, 1);
    mainLayout->addLayout(mode);

    auto* const basicTimeGroup = new QGroupBox(u"打卡时间"_s);
    auto* const basicTimeLayout = new QGridLayout(basicTimeGroup);
    basicTimeLayout->setColumnStretch(1, 1);

    auto* arrival = new QLabel(u"到达时间"_s);
    basicTimeLayout->addWidget(arrival, 0, 0);
    m_arrivalTimeEdit = new QTimeEdit();
    arrival->setBuddy(m_arrivalTimeEdit);
    m_arrivalTimeEdit->setDisplayFormat(u"hh:mm"_s);
    basicTimeLayout->addWidget(m_arrivalTimeEdit, 0, 1);

    auto* departure = new QLabel(u"离开时间"_s);
    basicTimeLayout->addWidget(departure, 1, 0);
    m_departureTimeEdit = new QTimeEdit();
    departure->setBuddy(m_departureTimeEdit);
    m_departureTimeEdit->setDisplayFormat(u"hh:mm"_s);
    basicTimeLayout->addWidget(m_departureTimeEdit, 1, 1);
    m_arrivalTimeEdit->setObjectName(u"arrivalEdit"_s);
    m_departureTimeEdit->setObjectName(u"departureEdit"_s);
    m_nextDay = new QCheckBox(u"次日"_s);
    m_nextDay->setObjectName(u"nextDay"_s);
    basicTimeLayout->addWidget(m_nextDay, 1, 2);

    mainLayout->addWidget(basicTimeGroup);

    m_needAverageCalCheckBox = new QCheckBox(u"计入加班目标统计"_s);
    m_needAverageCalCheckBox->setChecked(true);
    m_needAverageCalCheckBox->setToolTip(u"仅影响工作日数量和加班目标比较，总加班时长仍会统计"_s);
    mainLayout->addWidget(m_needAverageCalCheckBox);

    m_allWorkIsOvertimeCheckBox = new QCheckBox(u"当日工时全部计为加班"_s);
    m_allWorkIsOvertimeCheckBox->setObjectName(u"allWorkIsOvertimeCheckBox"_s);
    m_allWorkIsOvertimeCheckBox->setToolTip(u"扣除休息后的实际工时全部计为加班，当天标准工时为零。"_s);
    m_allWorkIsOvertimeCheckBox->setVisible(isWeekend(m_date));
    mainLayout->addWidget(m_allWorkIsOvertimeCheckBox);

    auto* const resultTitleLabel = new QLabel(u"计算结果"_s);
    resultTitleLabel->setObjectName(u"sectionTitleLabel"_s);
    mainLayout->addWidget(resultTitleLabel);

    auto* const resultPanel = new QWidget();
    resultPanel->setObjectName(u"calculationResultPanel"_s);
    auto* const resultLayout = new QVBoxLayout(resultPanel);
    resultLayout->setContentsMargins(14, 12, 14, 12);
    resultLayout->setSpacing(8);
    m_resultLabel = new QLabel();
    m_resultLabel->setObjectName(u"calculationResultLabel"_s);
    m_resultLabel->setWordWrap(true);
    resultLayout->addWidget(m_resultLabel);
    m_resultDetailLabel = new QLabel();
    m_resultDetailLabel->setObjectName(u"calculationResultDetailLabel"_s);
    m_resultDetailLabel->setWordWrap(true);
    resultLayout->addWidget(m_resultDetailLabel);

    auto* const resultMetricsLayout = new QGridLayout();
    resultMetricsLayout->setContentsMargins(0, 6, 0, 0);
    resultMetricsLayout->setHorizontalSpacing(10);
    resultMetricsLayout->setVerticalSpacing(7);
    resultMetricsLayout->setColumnStretch(1, 1);
    resultMetricsLayout->setColumnStretch(3, 1);
    m_actualWorkValueLabel = addResultMetric(*resultMetricsLayout, u"实际工时"_s, 0, 0);
    m_actualWorkValueLabel->setObjectName(u"actualWorkValueLabel"_s);
    m_standardWorkValueLabel = addResultMetric(*resultMetricsLayout, u"标准工时"_s, 0, 1);
    m_standardWorkValueLabel->setObjectName(u"standardWorkValueLabel"_s);
    m_breakValueLabel = addResultMetric(*resultMetricsLayout, u"休息时间"_s, 1, 0);
    m_breakValueLabel->setObjectName(u"breakValueLabel"_s);
    m_overtimeValueLabel = addResultMetric(*resultMetricsLayout, u"加班时间"_s, 1, 1);
    m_overtimeValueLabel->setObjectName(u"overtimeValueLabel"_s);
    resultLayout->addLayout(resultMetricsLayout);
    m_forecast = new QLabel();
    m_forecast->setWordWrap(true);
    m_forecast->setObjectName(u"forecast"_s);
    resultLayout->addWidget(m_forecast);
    mainLayout->addWidget(resultPanel, 1);

    auto* const actionLayout = new QHBoxLayout();
    actionLayout->setContentsMargins(0, 0, 0, 0);
    m_deleteButton = new QPushButton(u"删除记录"_s);
    m_deleteButton->setObjectName(u"deleteRecordButton"_s);
    m_deleteButton->setProperty("role", u"danger"_s);
    AttendanceTheme::setButtonIcon(*m_deleteButton, u"trash-2");
    actionLayout->addWidget(m_deleteButton);
    actionLayout->addStretch();
    auto* const cancelButton = new QPushButton(u"取消"_s);
    cancelButton->setObjectName(u"cancelButton"_s);
    actionLayout->addWidget(cancelButton);
    m_saveButton = new QPushButton(u"保存"_s);
    m_saveButton->setObjectName(u"primaryButton"_s);
    m_saveButton->setProperty("role", u"primary"_s);
    AttendanceTheme::setButtonIcon(*m_saveButton, u"save");
    m_saveButton->setDefault(true);
    actionLayout->addWidget(m_saveButton);

    connect(m_deleteButton, &QPushButton::clicked, this, &TimeSettingDialog::deleteAndClose);
    connect(m_saveButton, &QPushButton::clicked, this, &TimeSettingDialog::saveAndClose);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    mainLayout->addLayout(actionLayout);

    connect(m_arrivalTimeEdit, &QTimeEdit::timeChanged, this, &TimeSettingDialog::calculateWorkTime);
    connect(m_departureTimeEdit, &QTimeEdit::timeChanged, this, &TimeSettingDialog::calculateWorkTime);
    connect(m_needAverageCalCheckBox, &QCheckBox::toggled, this, &TimeSettingDialog::calculateWorkTime);
    connect(m_allWorkIsOvertimeCheckBox, &QCheckBox::toggled, this, &TimeSettingDialog::calculateWorkTime);

    loadRecord(*resultLayout);
    connect(m_nextDay, &QCheckBox::toggled, this, &TimeSettingDialog::calculateWorkTime);
    connect(m_state, &QComboBox::currentIndexChanged, this, &TimeSettingDialog::calculateWorkTime);
    const auto initialType = static_cast<DayType>(m_dayType->currentIndex());
    connect(m_dayType, &QComboBox::currentIndexChanged, this, [this, previousType = initialType](int index) mutable {
        const auto type = static_cast<DayType>(index);
        auto options = record();
        // The combo already shows the new type, but the punch controls still describe the previous one.
        options.dayType = previousType;
        previousType = type;
        if (type == DayType::Leave) {
            m_beforeLeave = options;
        }
        else if (m_beforeLeave) {
            options = *m_beforeLeave;
            m_beforeLeave.reset();
        }
        if (options.dayType != type) {
            AttendanceSettings::setDayType(options, m_date, type);
            const bool blank = !m_hasAttendance && options.state == RecordState::Complete;
            if (type == DayType::Leave || (blank && type != DayType::Automatic)) {
                options.state = RecordState::Marker;
            }
            else if (type == DayType::Automatic && options.state == RecordState::Marker) {
                options.state = RecordState::Complete;
            }
        }
        m_needAverageCalCheckBox->setChecked(options.needAverageCal);
        m_allWorkIsOvertimeCheckBox->setChecked(options.allWorkIsOvertime);
        m_state->setCurrentIndex(static_cast<int>(options.state));
        calculateWorkTime();
    });
}

void TimeSettingDialog::loadRecord(QVBoxLayout& resultLayout)
{
    QSettings settings;
    const auto storedRecord = AttendanceSettings::loadRecord(settings, m_date, m_schedule);
    if (!storedRecord && storedRecord.error() != AttendanceSettings::RecordReadError::Missing) {
        const bool corrupt = storedRecord.error() == AttendanceSettings::RecordReadError::Corrupt;
        m_resultLabel->setText(corrupt ? u"考勤记录已损坏"_s : u"日期超出支持范围"_s);
        setTone(*m_resultLabel, u"warning");
        m_resultDetailLabel->setText(corrupt ? u"请先备份数据，再恢复或删除这条记录。"_s : QString());
        m_arrivalTimeEdit->setEnabled(false);
        m_departureTimeEdit->setEnabled(false);
        m_needAverageCalCheckBox->setEnabled(false);
        m_allWorkIsOvertimeCheckBox->setEnabled(false);
        m_dayType->setEnabled(false);
        m_state->setEnabled(false);
        m_nextDay->setEnabled(false);
        m_saveButton->setEnabled(false);
        m_deleteButton->setVisible(corrupt);
        return;
    }
    m_deleteButton->setVisible(storedRecord.has_value());
    AttendanceRecord loadedRecord = storedRecord.value_or(AttendanceSettings::createRecord(m_date, m_schedule));
    m_schedule = loadedRecord.schedule;
    resultLayout.addWidget(createScheduleDetails(m_schedule));

    m_hasAttendance = storedRecord && storedRecord->state != RecordState::Marker;
    if (storedRecord && storedRecord->state == RecordState::Complete) {
        m_savedDeparture = AttendanceFormatter::departureText(*storedRecord);
    }
    m_dayType->setCurrentIndex(static_cast<int>(loadedRecord.dayType));
    m_state->setCurrentIndex(static_cast<int>(loadedRecord.state));
    m_nextDay->setChecked(loadedRecord.nextDay);
    if (!loadedRecord.arrivalTime.isValid()) {
        loadedRecord.arrivalTime = m_schedule.workStartTime;
    }
    if (!loadedRecord.departureTime.isValid()) {
        loadedRecord.departureTime = m_schedule.workEndTime;
    }
    const auto others = AttendanceSettings::loadMonth(settings, m_date, m_schedule, m_date);
    m_incompleteMonth = !others.corruptDates.isEmpty();
    m_otherDays = MonthlyStatisticsCalculator::buildReport(m_date, others.records, others.corruptDates, m_rules).totals;

    const QSignalBlocker arrivalBlocker(m_arrivalTimeEdit);
    const QSignalBlocker departureBlocker(m_departureTimeEdit);
    const QSignalBlocker averageBlocker(m_needAverageCalCheckBox);
    const QSignalBlocker overtimeBlocker(m_allWorkIsOvertimeCheckBox);
    m_allWorkIsOvertimeCheckBox->setChecked(loadedRecord.allWorkIsOvertime);
    m_needAverageCalCheckBox->setChecked(loadedRecord.needAverageCal);
    m_arrivalTimeEdit->setTime(loadedRecord.arrivalTime);
    m_departureTimeEdit->setTime(loadedRecord.departureTime);
    calculateWorkTime();
}

bool TimeSettingDialog::saveRecord() const
{
    QSettings settings;
    return AttendanceSettings::saveRecord(settings, m_date, record());
}
