#include "Settings/TimeSettingDialog.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include "Settings/AttendanceSettings.h"
#include "Widgets/CollapsibleGroupBox.h"
#include "Widgets/ShiftWarnings.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QRegularExpression>
#include <QGridLayout>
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
using namespace AttendanceTheme;

namespace {
    std::optional<QList<MinuteRange>> parseRanges(QString text)
    {
        static const QRegularExpression pattern(uR"(^([0-9]{1,2}):([0-5][0-9])\s*-\s*([0-9]{1,2}):([0-5][0-9])$)"_s);
        QList<MinuteRange> result;
        if (text.trimmed().isEmpty()) {
            return result;
        }
        for (const auto& item : text.replace(u'，', u',').split(u',')) {
            const auto match = pattern.match(item.trimmed());
            if (!match.hasMatch()) {
                return std::nullopt;
            }
            result.append({ match.captured(1).toInt() * 60 + match.captured(2).toInt(),
                            match.captured(3).toInt() * 60 + match.captured(4).toInt() });
        }
        return result;
    }

    QWidget* createScheduleDetails(const WorkSchedule& schedule)
    {
        const auto timeRange = [](QTime start, QTime end) {
            return u"%1–%2"_s.arg(start.toString(u"HH:mm"_s), end.toString(u"HH:mm"_s));
        };
        auto* const group =
            new CollapsibleGroupBox(u"本日标准时段　%1"_s.arg(timeRange(schedule.workStartTime, schedule.workEndTime)));
        group->setObjectName(u"scheduleDetails"_s);
        auto* const details = new QVBoxLayout();
        details->setContentsMargins(Gap, 0, 0, 0);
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
    m_rules(globalSettings.monthlyRules()),
    m_schedule(globalSettings.schedule),
    m_templates(globalSettings.plan.templates)
{
    setWindowTitle(u"考勤记录 - %1"_s.arg(date.toString(u"yyyy-MM-dd"_s)));
    setModal(true);
    setMinimumSize(420, 400);
    resize(510, 496);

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

    record.schedule = record.state == RecordState::Marker && m_original ? m_original->schedule : m_schedule;
    record.details = m_details;
    if (record.state == RecordState::Marker) {
        record.details.gaps.clear();
        record.details.leave.clear();
    }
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
    const bool invalidTime = complete && !WorkTimeCalculator::hasValidAttendanceRange(currentRecord);
    const bool missingType =
        marker && currentRecord.dayType == DayType::Automatic && currentRecord.details == DayDetails { };
    m_detailsButton->setText(currentRecord.details == DayDetails { } ? u"分段 / 请假 / 备注"_s : u"编辑详情 •"_s);
    m_detailsButton->setToolTip(AttendanceFormatter::dayDetails(currentRecord.details).join(u'\n'));
    setStyleProperty(*m_arrivalTimeEdit, "validationError", invalidTime);
    setStyleProperty(*m_departureTimeEdit, "validationError", invalidTime);
    m_saveButton->setEnabled(AttendanceRecords::validRecord(m_date, currentRecord));
    m_forecast->clear();
    m_forecast->hide();
    const auto showForecast = [&]() {
        const auto forecast = AttendanceStatistics::forecast(currentRecord, m_otherDays, m_rules);
        const auto guidance =
            AttendanceFormatter::forecastGuidance(currentRecord, forecast, m_rules, m_incompleteMonth);
        QStringList lines;
        for (qsizetype i = 0; i < guidance.size(); i += 2) {
            lines << guidance.mid(i, 2).join(u"     "_s);
        }
        m_forecast->setText(lines.join(u'\n'));
        m_forecast->setVisible(!guidance.isEmpty());
    };
    if (!AttendanceRecords::validIntervals(currentRecord)) {
        clearMetrics();
        m_resultLabel->setText(u"分段或请假时段无效"_s);
        m_resultDetailLabel->setText(u"请检查离岗范围、标准时段和全加班选项。"_s);
        m_resultDetailLabel->show();
        setTone(*m_resultLabel, u"warning");
        return;
    }
    if (!complete) {
        clearMetrics();
        if (!marker) {
            showForecast();
        }
        m_resultLabel->setText(marker ? AttendanceFormatter::dayTypeName(currentRecord.dayType) : u"待下班"_s);
        setTone(*m_resultLabel, u"neutral");
        m_resultDetailLabel->setText(missingType ? u"请选择日期类型"_s : u"未计入出勤和月度合计"_s);
        m_resultDetailLabel->show();
        return;
    }
    if (invalidTime) {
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
    showForecast();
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
    if (!currentRecord.details.gaps.isEmpty()) {
        details << u"%1 段打卡"_s.arg(currentRecord.details.gaps.size() + 1);
    }
    if (result.leaveMinutes > 0) {
        details << u"请假 " + AttendanceFormatter::formatMinutes(result.leaveMinutes);
    }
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

void TimeSettingDialog::editDetails()
{
    QDialog dialog(this);
    dialog.setWindowTitle(u"打卡分段、请假与备注"_s);
    auto* form = new QFormLayout(&dialog);
    auto* help = new QLabel(
        u"首到、末离在上一页设置。离岗填写每次下班到再次上班的区间。\n"
        u"按时间顺序用逗号分隔，如 10:00-10:30, 12:00-14:00。\n"
        u"次日 01:00 写作 25:00。请假须在本日标准时段内。"_s);
    help->setWordWrap(true);
    form->addRow(help);
    auto* gaps = new QLineEdit(AttendanceFormatter::ranges(m_details.gaps));
    auto* leave = new QLineEdit(AttendanceFormatter::ranges(m_details.leave));
    auto* note = new QLineEdit(m_details.note);
    auto* tags = new QLineEdit(m_details.tags.join(u", "_s));
    gaps->setObjectName(u"gaps"_s);
    leave->setObjectName(u"leave"_s);
    note->setObjectName(u"note"_s);
    tags->setObjectName(u"tags"_s);
    note->setMaxLength(500);
    tags->setPlaceholderText(u"逗号分隔，最多 16 个，每个 32 字"_s);
    form->addRow(u"离岗时段"_s, gaps);
    form->addRow(u"部分请假"_s, leave);
    form->addRow(u"当日备注"_s, note);
    form->addRow(u"标签"_s, tags);
    auto draft = record();
    const bool marker = draft.state == RecordState::Marker;
    gaps->setEnabled(!marker);
    leave->setEnabled(!marker);
    auto* error = new QLabel();
    error->setWordWrap(true);
    setTone(*error, u"warning");
    form->addRow(error);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(u"应用"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        const auto breaks = parseRanges(gaps->text());
        const auto absences = parseRanges(leave->text());
        if (!breaks || !absences) {
            error->setText(u"请按 HH:mm-HH:mm 填写时段。"_s);
            return;
        }
        DayDetails details { *breaks, *absences, note->text().trimmed() };
        for (const auto& tag : tags->text().replace(u'，', u',').split(u',')) {
            const auto name = tag.trimmed();
            if (name.size() > 32) {
                error->setText(u"每个标签不能超过 32 字。"_s);
                return;
            }
            if (!name.isEmpty() && !details.tags.contains(name)) {
                details.tags << name;
            }
        }
        draft.details = details;
        if (details.tags.size() > 16 || (!marker && !AttendanceRecords::validIntervals(draft))) {
            error->setText(u"请检查标签数量及时间：每类最多 32 段且不能重叠；离岗须在打卡内，按全加班时不能请假。"_s);
            return;
        }
        m_details = details;
        dialog.accept();
    });
    dialog.resize(460, 320);
    if (dialog.exec() == Accepted) {
        calculateWorkTime();
    }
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

void TimeSettingDialog::saveAndClose()
{
    const AttendanceRecord currentRecord = record();
    if (currentRecord.state == RecordState::Marker && currentRecord.dayType == DayType::Automatic &&
        currentRecord.details == DayDetails { }) {
        QMessageBox::warning(this, u"日期类型"_s, u"仅标注日期时请选择具体类型。"_s);
        return;
    }
    const bool removePunches =
        m_original && m_original->arrivalTime.isValid() && currentRecord.state == RecordState::Marker;
    const bool removeDeparture =
        m_original && m_original->departureTime.isValid() && currentRecord.state == RecordState::Pending;
    if (removePunches || removeDeparture) {
        const auto message = removePunches ? u"保存后将清除原打卡时间，仅保留日期标注。"_s
                                           : u"保存后将清除原离开时间（%1），记录改为待下班。"_s.arg(
                                                 AttendanceFormatter::departureText(*m_original));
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

    QSettings settings;
    const auto overlaps = AttendanceSettings::overlapsForChanges(settings, { { m_date, currentRecord } });
    if (!ShiftWarnings::confirm(this, overlaps)) {
        return;
    }
    if (!AttendanceSettings::saveRecord(settings, m_date, currentRecord)) {
        QMessageBox::warning(this, u"保存失败"_s, u"考勤记录无法保存，请检查设置存储权限。"_s);
        return;
    }

    accept();
}

void TimeSettingDialog::setupUi()
{
    auto* const mainLayout = new QVBoxLayout(this);
    mainLayout->setSizeConstraints(QLayout::SetDefaultConstraint, QLayout::SetMinimumSize);
    mainLayout->setContentsMargins(Margin, Margin, Margin, Margin);
    mainLayout->setSpacing(SectionGap);

    auto* const dateLabel =
        new QLabel(QLocale(QLocale::Chinese, QLocale::China).toString(m_date, u"yyyy年M月d日 dddd"_s));
    dateLabel->setObjectName(u"dialogDateLabel"_s);
    auto* heading = new QHBoxLayout();
    heading->addWidget(dateLabel, 1);
    m_detailsButton = new QPushButton();
    m_detailsButton->setObjectName(u"dayDetails"_s);
    heading->addWidget(m_detailsButton);
    connect(m_detailsButton, &QPushButton::clicked, this, &TimeSettingDialog::editDetails);
    mainLayout->addLayout(heading);
    auto* fields = new QGridLayout();
    fields->setSpacing(Gap);
    fields->setColumnStretch(1, 1);
    fields->setColumnStretch(3, 1);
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
    fields->addWidget(dayLabel, 0, 0);
    fields->addWidget(m_dayType, 0, 1);
    auto* stateLabel = new QLabel(u"记录状态"_s);
    stateLabel->setBuddy(m_state);
    fields->addWidget(stateLabel, 0, 2);
    fields->addWidget(m_state, 0, 3, 1, 2);

    auto* arrival = new QLabel(u"到达时间"_s);
    fields->addWidget(arrival, 1, 0);
    m_arrivalTimeEdit = new QTimeEdit();
    arrival->setBuddy(m_arrivalTimeEdit);
    m_arrivalTimeEdit->setDisplayFormat(u"hh:mm"_s);
    fields->addWidget(m_arrivalTimeEdit, 1, 1);

    auto* departure = new QLabel(u"离开时间"_s);
    fields->addWidget(departure, 1, 2);
    m_departureTimeEdit = new QTimeEdit();
    departure->setBuddy(m_departureTimeEdit);
    m_departureTimeEdit->setDisplayFormat(u"hh:mm"_s);
    fields->addWidget(m_departureTimeEdit, 1, 3);
    m_arrivalTimeEdit->setObjectName(u"arrivalEdit"_s);
    m_departureTimeEdit->setObjectName(u"departureEdit"_s);
    m_nextDay = new QCheckBox(u"次日"_s);
    m_nextDay->setObjectName(u"nextDay"_s);
    fields->addWidget(m_nextDay, 1, 4);
    mainLayout->addLayout(fields);

    m_needAverageCalCheckBox = new QCheckBox(u"计入加班目标统计"_s);
    m_needAverageCalCheckBox->setChecked(true);
    m_needAverageCalCheckBox->setToolTip(u"仅影响工作日数量和加班目标比较，总加班时长仍会统计"_s);
    auto* options = new QHBoxLayout();
    options->setSpacing(Margin);
    options->addWidget(m_needAverageCalCheckBox);

    m_allWorkIsOvertimeCheckBox = new QCheckBox(u"当日工时全部计为加班"_s);
    m_allWorkIsOvertimeCheckBox->setObjectName(u"allWorkIsOvertimeCheckBox"_s);
    m_allWorkIsOvertimeCheckBox->setToolTip(u"扣除休息后的实际工时全部计为加班，当天标准工时为零。"_s);
    m_allWorkIsOvertimeCheckBox->setVisible(isWeekend(m_date));
    options->addWidget(m_allWorkIsOvertimeCheckBox);
    options->addStretch();
    mainLayout->addLayout(options);

    auto* const resultPanel = new QWidget();
    resultPanel->setObjectName(u"calculationResultPanel"_s);
    auto* const resultLayout = new QVBoxLayout(resultPanel);
    resultLayout->setContentsMargins(Margin, SectionGap, Margin, SectionGap);
    resultLayout->setSpacing(Gap);
    resultLayout->setAlignment(Qt::AlignTop);
    m_resultLabel = new QLabel();
    m_resultLabel->setObjectName(u"calculationResultLabel"_s);
    m_resultLabel->setWordWrap(true);
    resultLayout->addWidget(m_resultLabel);
    m_resultDetailLabel = new QLabel();
    m_resultDetailLabel->setObjectName(u"calculationResultDetailLabel"_s);
    m_resultDetailLabel->setWordWrap(true);
    resultLayout->addWidget(m_resultDetailLabel);

    auto* const resultMetricsLayout = new QGridLayout();
    resultMetricsLayout->setContentsMargins(0, SmallGap, 0, SmallGap);
    resultMetricsLayout->setHorizontalSpacing(SectionGap);
    resultMetricsLayout->setVerticalSpacing(Gap);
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
            AttendanceRecords::setDayType(options, m_date, type);
            const bool blank =
                (!m_original || m_original->state == RecordState::Marker) && options.state == RecordState::Complete;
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
        m_resultDetailLabel->setText(corrupt ? u"原数据已保留。删除无法撤销，请先确认已有备份包含这一天。"_s
                                             : QString());
        m_detailsButton->setEnabled(false);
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
    AttendanceRecord loadedRecord = storedRecord.value_or(AttendanceRecords::createRecord(m_date, m_schedule));
    m_details = loadedRecord.details;
    if (storedRecord) {
        m_original = *storedRecord;
    }
    m_schedule = AttendanceRecords::scheduleForPunch(loadedRecord, m_schedule);
    auto* details = createScheduleDetails(m_schedule);
    if (!m_templates.isEmpty()) {
        auto* templates = new QComboBox();
        templates->setObjectName(u"dayTemplate"_s);
        templates->addItem(u"原作息（仅切换本日作息，不改打卡）"_s);
        templates->addItems(m_templates.keys());
        resultLayout.addWidget(templates);
        const auto apply = [this, templates, &resultLayout, details, original = m_schedule](int i) mutable {
            m_schedule = i ? m_templates.value(templates->currentText()) : original;
            auto* replacement = createScheduleDetails(m_schedule);
            delete resultLayout.replaceWidget(details, replacement);
            delete details;
            details = replacement;
            calculateWorkTime();
        };
        connect(templates, &QComboBox::currentIndexChanged, this, apply);
        connect(m_state, &QComboBox::currentIndexChanged, templates, [templates](int index) {
            templates->setEnabled(index != static_cast<int>(RecordState::Marker));
        });
    }
    resultLayout.addWidget(details);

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
    m_otherDays = AttendanceStatistics::buildMonthlyReport(m_date, others.records, others.corruptDates, m_rules).totals;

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
