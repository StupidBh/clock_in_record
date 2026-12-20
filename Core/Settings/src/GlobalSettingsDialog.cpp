#include "Settings/GlobalSettingsDialog.h"
#include "Application/Theme.h"
#include "Attendance/WorkTimeCalculator.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QJsonDocument>
#include <QMessageBox>
#include <QStandardPaths>
#include <QUuid>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTimeEdit>
#include <QTimer>
#include <QWheelEvent>

using namespace Qt::StringLiterals;
using namespace AttendanceTheme;

namespace {
    template<typename Editor>
    class FocusWheelEditor final : public Editor {
    public:
        explicit FocusWheelEditor(QScrollArea& scroll) :
            m_scroll(scroll)
        {
            this->setFocusPolicy(Qt::StrongFocus);
        }

    protected:
        void wheelEvent(QWheelEvent* event) override
        {
            if (this->hasFocus()) {
                Editor::wheelEvent(event);
                return;
            }
            auto* viewport = m_scroll.viewport();
            QWheelEvent forwarded(viewport->mapFromGlobal(event->globalPosition()),
                                  event->globalPosition(),
                                  event->pixelDelta(),
                                  event->angleDelta(),
                                  event->buttons(),
                                  event->modifiers(),
                                  event->phase(),
                                  event->inverted(),
                                  event->source(),
                                  event->pointingDevice());
            QApplication::sendEvent(viewport, &forwarded);
            event->accept();
        }

    private:
        QScrollArea& m_scroll;
    };

    QGridLayout* addSection(QVBoxLayout& body, const QString& title, const QString& description)
    {
        auto* panel = new QWidget();
        panel->setObjectName(u"settingsSection"_s);
        body.addWidget(panel);
        auto* grid = new QGridLayout(panel);
        grid->setContentsMargins(SectionGap, SectionGap, SectionGap, SectionGap);
        grid->setSpacing(Gap);
        grid->setColumnStretch(1, 1);
        grid->setColumnStretch(3, 1);
        auto* heading = new QLabel(title);
        heading->setObjectName(u"sectionTitleLabel"_s);
        grid->addWidget(heading, 0, 0, 1, 4);
        auto* hint = new QLabel(description);
        hint->setProperty("role", u"hint"_s);
        hint->setWordWrap(true);
        grid->addWidget(hint, 1, 0, 1, 4);
        return grid;
    }
} // namespace

GlobalSettingsDialog::GlobalSettingsDialog(QWidget* parent) :
    QDialog(parent)
{
    setupUi();
    m_saveTimer = new QTimer(this);
    m_saveTimer->setObjectName(u"globalSettingsSaveTimer"_s);
    m_saveTimer->setInterval(300);
    m_saveTimer->setSingleShot(true);
    connect(m_saveTimer, &QTimer::timeout, this, &GlobalSettingsDialog::save);
    connect(this, &QDialog::finished, this, &GlobalSettingsDialog::finishEditing);
    load();
}

GlobalSettingsDialog::~GlobalSettingsDialog()
{
    if (m_saveTimer->isActive()) {
        save();
    }
}

const AttendanceSettings::GlobalSettings& GlobalSettingsDialog::settings() const
{
    return m_settings;
}

QString GlobalSettingsDialog::storageError() const
{
    return m_storageError;
}

void GlobalSettingsDialog::reload()
{
    m_saveTimer->stop();
    m_storageError.clear();
    load();
    emit storageErrorChanged(m_storageError);
}

void GlobalSettingsDialog::setupUi()
{
    setObjectName(u"globalSettingsDialog"_s);
    setWindowTitle(u"全局设置"_s);
    setMinimumWidth(360);
    resize(440, 540);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(Margin, SectionGap, Margin, SectionGap);
    layout->setSpacing(SectionGap);
    auto* scroll = new QScrollArea();
    scroll->setObjectName(u"globalSettingsScrollArea"_s);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumHeight(120);
    layout->addWidget(scroll, 1);
    auto* body = new QWidget();
    auto* sections = new QVBoxLayout(body);
    sections->setContentsMargins(0, 0, 0, 0);
    sections->setSpacing(SectionGap);
    scroll->setWidget(body);

    auto* schedule = addSection(*sections, u"默认作息"_s, u"仅用于新记录，已有记录保留原作息。"_s);
    const auto timeEdit = [&](const QString& name) {
        auto* editor = new FocusWheelEditor<QTimeEdit>(*scroll);
        editor->setDisplayFormat(u"hh:mm"_s);
        editor->setAccessibleName(name);
        connect(editor, &QTimeEdit::timeChanged, this, &GlobalSettingsDialog::onEdited);
        return editor;
    };
    const auto addRange = [&](const int row, const QString& caption) {
        TimeRange range { timeEdit(caption + u"开始"), timeEdit(caption + u"结束"), new QLabel() };
        auto* label = new QLabel(caption);
        label->setBuddy(range.start);
        schedule->addWidget(label, row, 0);
        schedule->addWidget(range.start, row, 1);
        schedule->addWidget(new QLabel(u"至"_s), row, 2);
        schedule->addWidget(range.end, row, 3);
        range.error->setProperty("tone", u"error"_s);
        range.error->setWordWrap(true);
        schedule->addWidget(range.error, row + 1, 0, 1, 4);
        return range;
    };
    m_work = addRange(2, u"工作时段"_s);
    m_work.start->setObjectName(u"globalWorkStartEdit"_s);
    m_work.end->setObjectName(u"globalWorkEndEdit"_s);
    m_lunch = addRange(4, u"午休"_s);
    m_dinner = addRange(6, u"晚休"_s);
    m_mealTime = timeEdit(u"餐补起算时间"_s);
    schedule->addWidget(new QLabel(u"餐补起算"_s), 8, 0);
    schedule->addWidget(m_mealTime, 8, 1);

    auto* rules = addSection(*sections, u"统计规则"_s, u"调整后会重新计算当前和历史月份的统计。"_s);
    auto* target = new QLabel(u"日均加班目标"_s);
    rules->addWidget(target, 2, 0);
    m_targetHours = new FocusWheelEditor<QDoubleSpinBox>(*scroll);
    target->setBuddy(m_targetHours);
    m_targetHours->setObjectName(u"targetOvertimeHoursSpinBox"_s);
    m_targetHours->setRange(0.0, 24.0);
    m_targetHours->setDecimals(2);
    m_targetHours->setSingleStep(0.5);
    m_targetHours->setSuffix(u" 小时"_s);
    rules->addWidget(m_targetHours, 2, 1, 1, 3);
    m_offsetEnabled = new QCheckBox(u"加班抵扣缺少的标准工时"_s);
    m_offsetEnabled->setObjectName(u"overtimeOffsetsMissingWorkCheckBox"_s);
    rules->addWidget(m_offsetEnabled, 3, 0, 1, 4);
    m_mealEnabled = new QCheckBox(u"启用餐补统计"_s);
    rules->addWidget(m_mealEnabled, 4, 0, 1, 4);
    sections->addStretch();
    connect(m_targetHours, &QDoubleSpinBox::valueChanged, this, &GlobalSettingsDialog::onEdited);
    connect(m_offsetEnabled, &QCheckBox::toggled, this, &GlobalSettingsDialog::onEdited);
    connect(m_mealEnabled, &QCheckBox::toggled, m_mealTime, &QTimeEdit::setEnabled);
    connect(m_mealEnabled, &QCheckBox::toggled, this, &GlobalSettingsDialog::onEdited);

    auto* footer = new QHBoxLayout();
    m_status = new QLabel();
    m_status->setObjectName(u"settingsStatusLabel"_s);
    footer->addWidget(m_status, 1);
    m_error = new QLabel();
    m_error->setObjectName(u"settingsErrorLabel"_s);
    m_error->setWordWrap(true);
    footer->addWidget(m_error, 1);
    m_repair = new QPushButton(u"修复…"_s);
    m_repair->setObjectName(u"recoverSettings"_s);
    footer->addWidget(m_repair);
    connect(m_repair, &QPushButton::clicked, this, &GlobalSettingsDialog::recover);
    auto* close = new QPushButton(u"关闭"_s);
    footer->addWidget(close);
    layout->addLayout(footer);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
}

void GlobalSettingsDialog::load()
{
    m_loading = true;
    QSettings storage;
    m_settings = AttendanceSettings::loadGlobalSettings(storage);
    const auto& schedule = m_settings.schedule;
    m_work.start->setTime(schedule.workStartTime);
    m_work.end->setTime(schedule.workEndTime);
    m_lunch.start->setTime(schedule.lunchBreakStart);
    m_lunch.end->setTime(schedule.lunchBreakEnd);
    m_dinner.start->setTime(schedule.dinnerBreakStart);
    m_dinner.end->setTime(schedule.dinnerBreakEnd);
    m_mealTime->setTime(schedule.mealSubsidyTime);
    m_mealTime->setEnabled(m_settings.mealSubsidyEnabled);
    m_mealEnabled->setChecked(m_settings.mealSubsidyEnabled);
    m_offsetEnabled->setChecked(m_settings.overtimeOffsetsMissingWork);
    m_targetHours->setValue(m_settings.targetOvertimeMinutes / 60.0);
    m_loading = false;
    m_invalid = !validate(schedule);
    const bool locked = m_settings.requiresRepair && !AttendanceSettings::canAutoRepairGlobalSettings(storage);
    m_repair->setVisible(locked);
    findChild<QScrollArea*>(u"globalSettingsScrollArea"_s)->setEnabled(!locked);
    if (locked) {
        m_storageError = u"设置副本异常，暂停保存。请先选择修复。"_s;
    }
    else {
        if (m_settings.requiresRepair) {
            save();
        }
        // Never freeze an arbitrary fallback schedule into legacy punches while the selector is ambiguous.
        if (!m_settings.requiresRepair && !AttendanceSettings::migrateLegacyRecords(storage, m_settings.schedule)) {
            m_storageError = u"历史考勤记录无法完成迁移，请检查设置存储权限。"_s;
        }
    }
    showStatus(u"设置自动保存"_s, m_storageError);
}

void GlobalSettingsDialog::recover()
{
    QSettings store;
    const auto choices = AttendanceSettings::recoveryChoices(store);
    QMessageBox box(QMessageBox::Warning,
                    u"修复全局设置"_s,
                    u"将原始设置另存为本机未加密 INI 文件后再修复。请选择要保留的整份设置（含个人计划）。"_s,
                    QMessageBox::Cancel,
                    this);
    QMap<QAbstractButton*, int> buttons;
    for (const auto& [index, option] : choices.asKeyValueRange()) {
        auto* button = box.addButton(u"采用副本 %1"_s.arg(index + 1), QMessageBox::ActionRole);
        buttons.insert(button, index);
        box.setInformativeText(box.informativeText() +
                               u"副本 %1：%2–%3，目标 %4 分钟，%5 个模板、%6 笔调休\n"_s.arg(index + 1)
                                   .arg(option.schedule.workStartTime.toString(u"HH:mm"_s),
                                        option.schedule.workEndTime.toString(u"HH:mm"_s))
                                   .arg(option.targetOvertimeMinutes)
                                   .arg(option.plan.templates.size())
                                   .arg(option.plan.ledger.size()));
        const auto& s = option.schedule;
        box.setDetailedText(
            box.detailedText() +
            u"副本 %1：午休 %2–%3，晚休 %4–%5，餐补 %6，抵扣 %7\n个人计划（含费率，金额单位：分）\n"_s.arg(index + 1)
                .arg(s.lunchBreakStart.toString(u"HH:mm"_s),
                     s.lunchBreakEnd.toString(u"HH:mm"_s),
                     s.dinnerBreakStart.toString(u"HH:mm"_s),
                     s.dinnerBreakEnd.toString(u"HH:mm"_s),
                     option.mealSubsidyEnabled ? s.mealSubsidyTime.toString(u"HH:mm"_s) : u"关"_s,
                     option.overtimeOffsetsMissingWork ? u"开"_s : u"关"_s) +
            QString::fromUtf8(QJsonDocument(option.plan.toJson()).toJson()));
    }
    if (choices.isEmpty()) {
        buttons.insert(box.addButton(u"无可用副本，重置全部设置及个人计划"_s, QMessageBox::DestructiveRole), -1);
    }
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (!buttons.contains(box.clickedButton())) {
        return;
    }
    const auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto folder = QDir(root).filePath(u"Backups"_s);
    const auto file =
        QDir(folder).filePath(u"settings-"_s + QUuid::createUuid().toString(QUuid::WithoutBraces) + u".ini");
    if (root.isEmpty() || !QDir().mkpath(folder) || AttendanceSettings::recoveryChoices(store) != choices ||
        !AttendanceSettings::recoverSettings(store, buttons.value(box.clickedButton()), file)) {
        QMessageBox::warning(this, u"修复失败"_s, u"请检查存储权限或重新打开设置。"_s);
        return;
    }
    reload();
    emit settingsChanged();
    QMessageBox::information(this, u"修复完成"_s, u"原始设置已留存：\n"_s + file);
}

void GlobalSettingsDialog::onEdited()
{
    if (m_loading || !m_repair->isHidden()) {
        return;
    }
    const WorkSchedule schedule { .workStartTime = m_work.start->time(),
                                  .workEndTime = m_work.end->time(),
                                  .lunchBreakStart = m_lunch.start->time(),
                                  .lunchBreakEnd = m_lunch.end->time(),
                                  .dinnerBreakStart = m_dinner.start->time(),
                                  .dinnerBreakEnd = m_dinner.end->time(),
                                  .mealSubsidyTime = m_mealTime->time() };
    m_invalid = !validate(schedule);
    if (m_invalid) {
        m_saveTimer->stop();
        showStatus({ }, u"作息无效，关闭将放弃未保存的更改。"_s);
        return;
    }
    m_settings.schedule = schedule;
    m_settings.mealSubsidyEnabled = m_mealEnabled->isChecked();
    m_settings.overtimeOffsetsMissingWork = m_offsetEnabled->isChecked();
    m_settings.targetOvertimeMinutes = qRound(m_targetHours->value() * 60.0);
    showStatus(u"等待保存"_s);
    m_saveTimer->start();
    emit settingsChanged();
}

bool GlobalSettingsDialog::validate(const WorkSchedule& schedule)
{
    const auto errors = WorkTimeCalculator::validateSchedule(schedule);
    const auto mark = [](const TimeRange& range, const bool invalid, const QString& message) {
        setStyleProperty(*range.start, "validationError", invalid);
        setStyleProperty(*range.end, "validationError", invalid);
        range.error->setText(message);
        range.error->setVisible(invalid && !message.isEmpty());
    };
    const bool overlap = errors.lunchRange && errors.dinnerRange && schedule.lunchBreakStart < schedule.lunchBreakEnd &&
                         schedule.dinnerBreakStart < schedule.dinnerBreakEnd;
    mark(m_work, errors.workRange, u"下班时间必须晚于上班时间。"_s);
    mark(m_lunch, errors.lunchRange, overlap ? QString() : u"午休结束时间必须晚于开始时间。"_s);
    mark(m_dinner, errors.dinnerRange, overlap ? u"午休与晚休不能重叠。"_s : u"晚休结束时间必须晚于开始时间。"_s);
    setStyleProperty(*m_mealTime, "validationError", errors.mealSubsidyTime);
    return !errors.any();
}

void GlobalSettingsDialog::showStatus(const QString& status, const QString& error)
{
    m_status->setText(status);
    m_status->setVisible(error.isEmpty());
    m_error->setText(error);
    m_error->setVisible(!error.isEmpty());
}

void GlobalSettingsDialog::save()
{
    m_saveTimer->stop();
    QSettings storage;
    if (AttendanceSettings::saveGlobalSettings(storage, m_settings)) {
        m_settings.requiresRepair = false;
        m_storageError.clear();
    }
    else {
        m_storageError = u"全局设置无法保存，请检查设置存储权限。"_s;
    }
    showStatus(u"已保存"_s, m_storageError);
    emit storageErrorChanged(m_storageError);
}

void GlobalSettingsDialog::finishEditing()
{
    if (m_invalid) {
        load();
        showStatus(u"已恢复上次保存的设置"_s, m_storageError);
        emit settingsChanged();
    }
    else if (m_saveTimer->isActive()) {
        save();
    }
}
