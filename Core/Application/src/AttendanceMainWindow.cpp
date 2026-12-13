#include "Application/AttendanceMainWindow.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/MonthlyStatisticsCalculator.h"
#include "Attendance/MonthlyCsv.h"

#include <QFileDialog>
#include <QSaveFile>
#include "Attendance/WorkTimeCalculator.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/TimeSettingDialog.h"
#include "Widgets/MonthlyStatisticsPanel.h"
#include "Widgets/TodayAttendancePanel.h"
#include "Widgets/AttendanceTools.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSizePolicy>
#include <QSplitter>
#include <QStringView>
#include <QTextCharFormat>
#include <QTimeEdit>
#include <QTimer>
#include <QVariant>
#include <QWheelEvent>

#include <array>
#include <optional>
#include <utility>

using namespace Qt::StringLiterals;

namespace {
    void forwardWheelToScrollArea(QWidget& source, QWheelEvent& event)
    {
        for (QWidget* parent = source.parentWidget(); parent; parent = parent->parentWidget()) {
            auto* const scrollArea = qobject_cast<QScrollArea*>(parent);
            if (!scrollArea) {
                continue;
            }

            QWidget* const viewport = scrollArea->viewport();
            const QPointF viewportPosition = viewport->mapFromGlobal(event.globalPosition().toPoint());
            QWheelEvent forwardedEvent(viewportPosition,
                                       event.globalPosition(),
                                       event.pixelDelta(),
                                       event.angleDelta(),
                                       event.buttons(),
                                       event.modifiers(),
                                       event.phase(),
                                       event.inverted(),
                                       event.source(),
                                       event.pointingDevice());
            QApplication::sendEvent(viewport, &forwardedEvent);
            event.accept();
            return;
        }

        event.ignore();
    }

    template<typename Editor>
    class FocusWheelEditor final : public Editor {
    public:
        explicit FocusWheelEditor(QWidget* parent = nullptr) :
            Editor(parent)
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

            forwardWheelToScrollArea(*this, *event);
        }
    };

    using FocusWheelTimeEdit = FocusWheelEditor<QTimeEdit>;
    using FocusWheelDoubleSpinBox = FocusWheelEditor<QDoubleSpinBox>;

    struct MonthRange
    {
        QDate first;
        QDate last;
    };

    [[nodiscard]] std::optional<MonthRange> monthRange(const int year, const int month)
    {
        const QDate first(year, month, 1);
        if (!first.isValid()) {
            return std::nullopt;
        }

        return MonthRange { .first = first, .last = first.addDays(first.daysInMonth() - 1) };
    }

    [[nodiscard]] std::optional<MonthRange> calendarDisplayRange(const int year,
                                                                 const int month,
                                                                 const Qt::DayOfWeek firstDayOfWeek,
                                                                 const QDate& minimumDate,
                                                                 const QDate& maximumDate)
    {
        const auto monthDates = monthRange(year, month);
        if (!monthDates) {
            return std::nullopt;
        }

        const int weekdayOffset = (monthDates->first.dayOfWeek() - static_cast<int>(firstDayOfWeek) + 7) % 7;
        // QCalendarWidget shows the preceding week when the month starts in column zero.
        const QDate displayFirst = monthDates->first.addDays(weekdayOffset == 0 ? -7 : -weekdayOffset);
        return MonthRange { .first = qMax(displayFirst, minimumDate),
                            .last = qMin(displayFirst.addDays(41), maximumDate) };
    }

    [[nodiscard]] std::optional<QDate>
        boundedMonth(const int year, const int month, const QDate& minimumDate, const QDate& maximumDate)
    {
        const QDate minimumMonth(minimumDate.year(), minimumDate.month(), 1);
        const QDate maximumMonth(maximumDate.year(), maximumDate.month(), 1);
        if (year < minimumMonth.year() || (year == minimumMonth.year() && month < minimumMonth.month())) {
            return minimumMonth;
        }
        if (year > maximumMonth.year() || (year == maximumMonth.year() && month > maximumMonth.month())) {
            return maximumMonth;
        }

        const QDate requestedMonth(year, month, 1);
        if (!requestedMonth.isValid()) {
            return std::nullopt;
        }
        return requestedMonth;
    }

    struct SettingsSection
    {
        QWidget* widget;
        QGridLayout* layout;
    };

    [[nodiscard]] SettingsSection createSettingsSection(const QStringView title)
    {
        auto* const widget = new QWidget();
        auto* const layout = new QGridLayout(widget);
        layout->setContentsMargins(0, 4, 0, 6);
        layout->setHorizontalSpacing(10);
        layout->setVerticalSpacing(8);
        layout->setColumnStretch(1, 1);

        auto* const titleLabel = new QLabel(title.toString());
        titleLabel->setObjectName(u"formSectionLabel"_s);
        layout->addWidget(titleLabel, 0, 0, 1, 2);
        return { .widget = widget, .layout = layout };
    }

    QTimeEdit* addTimeEditor(QGridLayout& layout, const QStringView label, const int row)
    {
        auto* caption = new QLabel(label.toString());
        layout.addWidget(caption, row, 0);
        auto* const editor = new FocusWheelTimeEdit();
        caption->setBuddy(editor);
        editor->setDisplayFormat(u"hh:mm"_s);
        layout.addWidget(editor, row, 1);
        return editor;
    }

    QLabel* addInlineError(QGridLayout& layout, int row, const QString& message)
    {
        auto* label = new QLabel(message);
        label->setProperty("tone", u"error"_s);
        label->setWordWrap(true);
        label->hide();
        layout.addWidget(label, row, 0, 1, 2);
        return label;
    }

    [[nodiscard]] bool isOwnedBy(const QObject* object, const QObject* owner)
    {
        for (const QObject* current = object; current; current = current->parent()) {
            if (current == owner) {
                return true;
            }
        }

        return false;
    }
} // namespace

AttendanceMainWindow::AttendanceMainWindow(QWidget* parent) :
    QMainWindow(parent)
{
    setWindowTitle(u"打卡管理系统"_s);
    setMinimumSize(720, 520);
    resize(980, 700);

    setupUi();
    qApp->installEventFilter(this);
}

AttendanceMainWindow::~AttendanceMainWindow()
{
    flushPendingGlobalSettings();
}

void AttendanceMainWindow::raiseAndActivate()
{
    show();
    setWindowState(windowState() & ~Qt::WindowMinimized);
    raise();
    activateWindow();
}

bool AttendanceMainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::MouseButtonPress && m_calendar) {
        auto* clickedWidget = qobject_cast<QWidget*>(watched);
        if (clickedWidget && !isOwnedBy(clickedWidget, m_calendar)) {
            m_calendar->clearDateSelection();
        }
    }

    return QMainWindow::eventFilter(watched, event);
}

void AttendanceMainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if ((event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::StyleChange) && m_calendar) {
        // Qt propagates the new stylesheet after the application palette event.
        QTimer::singleShot(0, this, &AttendanceMainWindow::updateCalendarAppearance);
    }
}

void AttendanceMainWindow::onDateClicked(const QDate& date)
{
    auto globalSettings = currentGlobalSettings();
    if (!WorkTimeCalculator::hasValidSchedule(globalSettings.schedule)) {
        globalSettings = AttendanceSettings::loadGlobalSettings(QSettings { });
    }
    TimeSettingDialog dialog(date, globalSettings, this);
    if (dialog.exec() == QDialog::Accepted) {
        reloadMonthData();
    }
}

void AttendanceMainWindow::onMonthChanged(const int year, const int month)
{
    const auto normalizedMonth = boundedMonth(year, month, m_calendar->minimumDate(), m_calendar->maximumDate());
    if (!normalizedMonth) {
        return;
    }
    if (normalizedMonth->year() != year || normalizedMonth->month() != month) {
        m_calendar->setCurrentPage(normalizedMonth->year(), normalizedMonth->month());
    }

    if (m_monthRefreshPending) {
        return;
    }

    m_monthRefreshPending = true;
    QTimer::singleShot(0, this, [this]() {
        m_monthRefreshPending = false;
        reloadMonthData();
    });
}

void AttendanceMainWindow::onDeleteRequested(const QDate& date)
{
    // 确认删除
    const auto response = QMessageBox::question(this,
                                                u"确认删除"_s,
                                                u"确定要删除 %1 的考勤记录吗？"_s.arg(date.toString(u"yyyy-MM-dd"_s)),
                                                QMessageBox::Yes | QMessageBox::No,
                                                QMessageBox::No);

    if (response == QMessageBox::Yes) {
        deleteAttendanceRecord(date);
    }
}

void AttendanceMainWindow::onGlobalSettingsChanged()
{
    if (m_loadingSettings) {
        return;
    }
    if (!updateSettingsValidation()) {
        m_globalSettingsSaveTimer->stop();
        m_globalSettingsErrorLabel->setText(u"作息无效，关闭将放弃未保存的更改。"_s);
        return;
    }

    m_globalSettingsErrorLabel->clear();
    m_globalSettingsStatusLabel->setText(u"等待保存"_s);
    m_globalSettingsSaveTimer->start();
    scheduleMonthlyStatisticsUpdate();
}

void AttendanceMainWindow::setupUi()
{
    auto* const centralWidget = new QWidget();
    setCentralWidget(centralWidget);

    auto* const mainLayout = new QVBoxLayout(centralWidget);
    using namespace AttendanceTheme;
    mainLayout->setContentsMargins(Margin, SectionGap, Margin, SectionGap);
    mainLayout->setSpacing(SectionGap);

    auto* const titleLabel = new QLabel(u"考勤日历"_s);
    titleLabel->setObjectName(u"pageTitleLabel"_s);
    titleLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    titleLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* toolbar = new QHBoxLayout();
    toolbar->setSpacing(Gap);
    toolbar->addWidget(titleLabel);
    toolbar->addStretch();
    auto* batch = new QPushButton(u"批量编辑"_s);
    setButtonIcon(*batch, u"calendar-range");
    batch->setObjectName(u"batchEdit"_s);
    toolbar->addWidget(batch);
    auto* annual = new QPushButton(u"年度统计"_s);
    setButtonIcon(*annual, u"chart-column");
    annual->setObjectName(u"annualReport"_s);
    toolbar->addWidget(annual);
    m_settingsButton = new QPushButton(u"全局设置"_s);
    setButtonIcon(*m_settingsButton, u"settings");
    m_settingsButton->setObjectName(u"openSettings"_s);
    toolbar->addWidget(m_settingsButton);
    mainLayout->addLayout(toolbar);
    connect(batch, &QPushButton::clicked, this, [this]() {
        if (!WorkTimeCalculator::hasValidSchedule(currentSchedule())) {
            QMessageBox::warning(this, u"作息无效"_s, u"请先修正全局作息。"_s);
            return;
        }
        const QDate first(m_calendar->yearShown(), m_calendar->monthShown(), 1);
        if (AttendanceTools::editRange(this, first, currentSchedule())) {
            reloadMonthData();
        }
    });
    connect(annual, &QPushButton::clicked, this, [this]() {
        AttendanceTools::showYear(this, m_calendar->yearShown(), currentGlobalSettings());
    });

    auto* const splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(SectionGap);

    auto* const leftLayout = new QVBoxLayout();
    leftLayout->setContentsMargins(1, 1, 1, 1);
    leftLayout->setSpacing(0);

    m_today = new TodayAttendancePanel(this);
    mainLayout->addWidget(m_today);
    connect(m_today, &TodayAttendancePanel::recordChanged, this, &AttendanceMainWindow::reloadMonthData);
    connect(m_today, &TodayAttendancePanel::editRequested, this, &AttendanceMainWindow::onDateClicked);
    connect(m_today, &TodayAttendancePanel::activateRequested, this, &AttendanceMainWindow::raiseAndActivate);
    m_calendar = new CustomCalendarWidget();
    m_calendar->setLocale(QLocale::Chinese);
    m_calendar->setFirstDayOfWeek(Qt::Monday);
    m_calendar->setGridVisible(true);
    auto* navigation = m_calendar->findChild<QWidget*>(u"qt_calendar_navigationbar"_s);
    auto* navLayout = navigation ? qobject_cast<QHBoxLayout*>(navigation->layout()) : nullptr;
    auto* viewModes = new QHBoxLayout();
    viewModes->setSpacing(0);
    auto* modes = new QButtonGroup(m_calendar);
    auto* punches = new QPushButton(u"打卡"_s);
    punches->setObjectName(u"punchView"_s);
    m_hoursView = new QPushButton(u"工时"_s);
    m_hoursView->setObjectName(u"hoursView"_s);
    for (auto* button : { punches, m_hoursView }) {
        button->setProperty("role", u"segment"_s);
        button->setCheckable(true);
        modes->addButton(button);
        viewModes->addWidget(button);
    }
    punches->setChecked(true);
    punches->setToolTip(u"查看打卡时间"_s);
    m_hoursView->setToolTip(u"查看实际工时与加班或缺口"_s);
    connect(m_hoursView, &QPushButton::toggled, this, &AttendanceMainWindow::updateCalendarAppearance);
    if (navLayout) {
        navLayout->addSpacing(Gap);
        navLayout->addLayout(viewModes);
    }
    else {
        toolbar->addLayout(viewModes);
    }
    leftLayout->addWidget(m_calendar);
    auto* legend = new QHBoxLayout();
    legend->setContentsMargins(SectionGap, Gap, SectionGap, Gap);
    legend->setSpacing(Gap);
    const auto addKey = [&](const QString& text, DayTone tone) {
        auto* key = new QLabel(text);
        key->setProperty("dayTone", static_cast<int>(tone));
        key->setAlignment(Qt::AlignCenter);
        legend->addWidget(key);
    };
    addKey(u"达标"_s, DayTone::Normal);
    addKey(u"加班"_s, DayTone::Extra);
    addKey(u"缺口"_s, DayTone::Short);
    addKey(u"待下班"_s, DayTone::Pending);
    addKey(u"标注"_s, DayTone::Marker);
    legend->addStretch();
    auto* hint = new QLabel(u"点击日期编辑"_s);
    hint->setObjectName(u"calendarHint"_s);
    legend->addWidget(hint);
    leftLayout->addLayout(legend);

    auto* const leftWidget = new QWidget();
    leftWidget->setObjectName(u"calendarPanel"_s);
    leftWidget->setLayout(leftLayout);
    splitter->addWidget(leftWidget);

    auto* const rightWidget = new QWidget();
    rightWidget->setObjectName(u"inspectorPanel"_s);
    auto* const rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(Margin, Gap, Margin, Margin);

    m_statistics = new MonthlyStatisticsPanel();
    rightLayout->addWidget(m_statistics);
    connect(m_statistics, &MonthlyStatisticsPanel::editRequested, this, &AttendanceMainWindow::onDateClicked);
    connect(m_statistics, &MonthlyStatisticsPanel::exportRequested, this, &AttendanceMainWindow::exportMonthlyCsv);

    rightLayout->addStretch();
    setupSettingsDialog();

    auto* const inspectorScrollArea = new QScrollArea();
    inspectorScrollArea->setObjectName(u"inspectorScrollArea"_s);
    inspectorScrollArea->setWidgetResizable(true);
    inspectorScrollArea->setFrameShape(QFrame::NoFrame);
    inspectorScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    inspectorScrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    inspectorScrollArea->setMinimumWidth(280);
    inspectorScrollArea->setMaximumWidth(380);
    inspectorScrollArea->setWidget(rightWidget);
    splitter->addWidget(inspectorScrollArea);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 640, 300 });

    mainLayout->addWidget(splitter, 1);

    connect(m_calendar, &QCalendarWidget::clicked, this, &AttendanceMainWindow::onDateClicked);
    connect(m_calendar, &CustomCalendarWidget::editRequested, this, &AttendanceMainWindow::onDateClicked);
    connect(m_calendar, &QCalendarWidget::currentPageChanged, this, &AttendanceMainWindow::onMonthChanged);
    connect(m_calendar, &CustomCalendarWidget::deleteRequested, this, &AttendanceMainWindow::onDeleteRequested);
    reloadMonthData();
}

void AttendanceMainWindow::setupSettingsDialog()
{
    auto* dialog = new QDialog(this);
    dialog->setObjectName(u"globalSettingsDialog"_s);
    dialog->setWindowTitle(u"全局设置"_s);
    dialog->resize(420, 600);
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(12);
    connect(m_settingsButton, &QPushButton::clicked, dialog, &QDialog::open);

    auto* const globalDetailsWidget = new QWidget();
    auto* const globalDetailsLayout = new QVBoxLayout(globalDetailsWidget);
    globalDetailsLayout->setContentsMargins(0, 0, 0, 0);
    globalDetailsLayout->setSpacing(10);

    const SettingsSection schedule = createSettingsSection(u"新记录的默认作息"_s);
    m_globalWorkStartEdit = addTimeEditor(*schedule.layout, u"上班时间"_s, 1);
    m_globalWorkStartEdit->setObjectName(u"globalWorkStartEdit"_s);
    m_globalWorkEndEdit = addTimeEditor(*schedule.layout, u"下班时间"_s, 2);
    m_workError = addInlineError(*schedule.layout, 3, u"下班时间必须晚于上班时间。"_s);
    m_globalLunchStartEdit = addTimeEditor(*schedule.layout, u"午餐开始"_s, 4);
    m_globalLunchEndEdit = addTimeEditor(*schedule.layout, u"午餐结束"_s, 5);
    m_lunchError = addInlineError(*schedule.layout, 6, u"午餐结束时间必须晚于开始时间。"_s);
    m_globalDinnerStartEdit = addTimeEditor(*schedule.layout, u"晚餐开始"_s, 7);
    m_globalDinnerEndEdit = addTimeEditor(*schedule.layout, u"晚餐结束"_s, 8);
    m_dinnerError = addInlineError(*schedule.layout, 9, u"晚餐结束时间必须晚于开始时间。"_s);
    m_globalMealSubsidyTimeEdit = addTimeEditor(*schedule.layout, u"餐补起算时间"_s, 10);
    globalDetailsLayout->addWidget(schedule.widget);

    const SettingsSection rules = createSettingsSection(u"适用于历史记录的统计规则"_s);
    m_mealSubsidyEnabledCheckBox = new QCheckBox(u"启用餐补统计"_s);
    rules.layout->addWidget(m_mealSubsidyEnabledCheckBox, 1, 0, 1, 2);
    auto* targetLabel = new QLabel(u"日均加班目标"_s);
    rules.layout->addWidget(targetLabel, 2, 0);
    m_targetOvertimeHoursSpinBox = new FocusWheelDoubleSpinBox();
    targetLabel->setBuddy(m_targetOvertimeHoursSpinBox);
    m_targetOvertimeHoursSpinBox->setObjectName(u"targetOvertimeHoursSpinBox"_s);
    m_targetOvertimeHoursSpinBox->setRange(0.0, 24.0);
    m_targetOvertimeHoursSpinBox->setDecimals(2);
    m_targetOvertimeHoursSpinBox->setSingleStep(0.5);
    m_targetOvertimeHoursSpinBox->setSuffix(u" 小时"_s);
    rules.layout->addWidget(m_targetOvertimeHoursSpinBox, 2, 1);
    m_overtimeOffsetsMissingWorkCheckBox = new QCheckBox(u"加班抵扣缺少的标准工时"_s);
    m_overtimeOffsetsMissingWorkCheckBox->setObjectName(u"overtimeOffsetsMissingWorkCheckBox"_s);
    rules.layout->addWidget(m_overtimeOffsetsMissingWorkCheckBox, 3, 0, 1, 2);
    globalDetailsLayout->addWidget(rules.widget);

    m_globalSettingsStatusLabel = new QLabel(u"设置自动保存"_s);
    m_globalSettingsStatusLabel->setObjectName(u"settingsStatusLabel"_s);

    m_globalSettingsErrorLabel = new QLabel();
    m_globalSettingsErrorLabel->setObjectName(u"settingsErrorLabel"_s);
    m_globalSettingsErrorLabel->setWordWrap(true);
    m_globalSettingsErrorLabel->setVisible(false);

    auto* const globalSettingsScrollArea = new QScrollArea();
    globalSettingsScrollArea->setObjectName(u"globalSettingsScrollArea"_s);
    globalSettingsScrollArea->setWidgetResizable(true);
    globalSettingsScrollArea->setFrameShape(QFrame::NoFrame);
    globalSettingsScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    globalSettingsScrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    globalSettingsScrollArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    globalSettingsScrollArea->setMinimumHeight(120);
    globalSettingsScrollArea->setWidget(globalDetailsWidget);

    dialog->setMinimumWidth(360);
    layout->addWidget(globalSettingsScrollArea, 1);
    auto* footer = new QHBoxLayout();
    footer->addWidget(m_globalSettingsStatusLabel, 1);
    footer->addWidget(m_globalSettingsErrorLabel, 1);
    auto* close = new QPushButton(u"关闭"_s);
    footer->addWidget(close);
    layout->addLayout(footer);
    connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(dialog, &QDialog::finished, this, [this]() {
        if (!WorkTimeCalculator::hasValidSchedule(currentSchedule())) {
            loadGlobalSettings();
            updateSettingsValidation();
            m_globalSettingsStatusLabel->setText(u"已恢复上次保存的设置"_s);
            if (!m_settingsButton->toolTip().isEmpty()) {
                showSettingsError(m_settingsButton->toolTip());
            }
            scheduleMonthlyStatisticsUpdate();
        }
        flushPendingGlobalSettings();
    });

    m_globalSettingsSaveTimer = new QTimer(this);
    m_globalSettingsSaveTimer->setObjectName(u"globalSettingsSaveTimer"_s);
    m_globalSettingsSaveTimer->setInterval(300);
    m_globalSettingsSaveTimer->setSingleShot(true);
    connect(m_globalSettingsSaveTimer, &QTimer::timeout, this, &AttendanceMainWindow::persistGlobalSettings);

    loadGlobalSettings();
    if (!migrateLegacyRecordsToCurrentSchedule()) {
        showSettingsError(u"历史考勤记录无法完成迁移，请检查设置存储权限。"_s);
    }

    const std::array timeEditors {
        m_globalWorkStartEdit,   m_globalWorkEndEdit,   m_globalLunchStartEdit,      m_globalLunchEndEdit,
        m_globalDinnerStartEdit, m_globalDinnerEndEdit, m_globalMealSubsidyTimeEdit,
    };
    for (QTimeEdit* timeEditor : timeEditors) {
        connect(timeEditor, &QTimeEdit::timeChanged, this, &AttendanceMainWindow::onGlobalSettingsChanged);
    }
    connect(m_mealSubsidyEnabledCheckBox, &QCheckBox::toggled, m_globalMealSubsidyTimeEdit, &QTimeEdit::setEnabled);
    connect(m_mealSubsidyEnabledCheckBox, &QCheckBox::toggled, this, &AttendanceMainWindow::onGlobalSettingsChanged);
    connect(m_overtimeOffsetsMissingWorkCheckBox,
            &QCheckBox::toggled,
            this,
            &AttendanceMainWindow::onGlobalSettingsChanged);
    connect(m_targetOvertimeHoursSpinBox, &QDoubleSpinBox::valueChanged, this, [this](double hours) {
        if (m_loadingSettings) {
            return;
        }
        m_targetMinutesPerDay = qRound(hours * 60.0);
        onGlobalSettingsChanged();
    });
}

bool AttendanceMainWindow::updateSettingsValidation()
{
    using AttendanceTheme::setStyleProperty;
    const auto errors = WorkTimeCalculator::validateSchedule(currentSchedule());
    m_workError->setVisible(errors.workRange);
    m_lunchError->setVisible(errors.lunchRange);
    m_dinnerError->setVisible(errors.dinnerRange);
    const bool overlap = errors.lunchRange && errors.dinnerRange &&
                         m_globalLunchStartEdit->time() < m_globalLunchEndEdit->time() &&
                         m_globalDinnerStartEdit->time() < m_globalDinnerEndEdit->time();
    m_lunchError->setText(overlap ? u"午餐与晚餐时间不能重叠。"_s : u"午餐结束时间必须晚于开始时间。"_s);
    m_dinnerError->setText(overlap ? u"午餐与晚餐时间不能重叠。"_s : u"晚餐结束时间必须晚于开始时间。"_s);
    setStyleProperty(*m_globalWorkStartEdit, "validationError", errors.workRange);
    setStyleProperty(*m_globalWorkEndEdit, "validationError", errors.workRange);
    setStyleProperty(*m_globalLunchStartEdit, "validationError", errors.lunchRange);
    setStyleProperty(*m_globalLunchEndEdit, "validationError", errors.lunchRange);
    setStyleProperty(*m_globalDinnerStartEdit, "validationError", errors.dinnerRange);
    setStyleProperty(*m_globalDinnerEndEdit, "validationError", errors.dinnerRange);
    setStyleProperty(*m_globalMealSubsidyTimeEdit, "validationError", errors.mealSubsidyTime);
    const bool isValid = !errors.any();
    m_globalSettingsErrorLabel->setVisible(!isValid);
    m_globalSettingsStatusLabel->setVisible(isValid);
    return isValid;
}

void AttendanceMainWindow::showSettingsError(const QString& message)
{
    m_globalSettingsStatusLabel->hide();
    m_globalSettingsErrorLabel->show();
    m_globalSettingsErrorLabel->setText(message);
    m_settingsButton->setText(u"设置异常"_s);
    m_settingsButton->setToolTip(message);
}

void AttendanceMainWindow::deleteAttendanceRecord(const QDate& date)
{
    QSettings settings;
    if (!AttendanceSettings::removeRecord(settings, date)) {
        QMessageBox::warning(this, u"删除失败"_s, u"考勤记录无法删除，请检查设置存储权限。"_s);
        return;
    }

    reloadMonthData();
}

void AttendanceMainWindow::reloadMonthData()
{
    const auto dates = calendarDisplayRange(m_calendar->yearShown(),
                                            m_calendar->monthShown(),
                                            m_calendar->firstDayOfWeek(),
                                            m_calendar->minimumDate(),
                                            m_calendar->maximumDate());
    if (!dates) {
        return;
    }

    m_visible = AttendanceSettings::loadRange(QSettings { }, dates->first, dates->last, currentSchedule());
    m_statisticsRefreshPending = false;
    updateMonthlyStatistics();
}

void AttendanceMainWindow::exportMonthlyCsv()
{
    reloadMonthData();
    const QDate month = m_monthlyReport.month;
    const QByteArray report = MonthlyCsv::render(m_monthlyReport);
    QFileDialog dialog(this, u"导出月度考勤"_s);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilter(u"CSV 文件 (*.csv)"_s);
    dialog.setDefaultSuffix(u"csv"_s);
    dialog.selectFile(u"考勤-%1.csv"_s.arg(month.toString(u"yyyy-MM"_s)));
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    QSaveFile file(dialog.selectedFiles().first());
    if (!file.open(QIODevice::WriteOnly) || file.write(report) != report.size() || !file.commit()) {
        QMessageBox::warning(this, u"导出失败"_s, file.errorString());
    }
}

void AttendanceMainWindow::updateCalendarAppearance()
{
    const QPalette calendarPalette = QApplication::palette();
    QMap<QDate, CalendarAttendanceData> attendanceData;
    QMap<QDate, QTextCharFormat> dateFormats;

    for (auto it = m_visible.records.constBegin(); it != m_visible.records.constEnd(); ++it) {
        const AttendanceRecord& record = it.value();
        const auto raw = WorkTimeCalculator::calculateWorkTimeResult(record);
        const auto result =
            WorkTimeCalculator::applyOvertimeOffset(raw, m_overtimeOffsetsMissingWorkCheckBox->isChecked());
        const bool marker = record.state == RecordState::Marker;
        const bool pending = record.state == RecordState::Pending;
        const bool meal =
            MonthlyStatisticsCalculator::countsMealSubsidy(record, m_mealSubsidyEnabledCheckBox->isChecked());
        const auto type = AttendanceFormatter::dayTypeName(record.dayType);
        CalendarAttendanceData cell;
        cell.excludedFromTarget = !marker && !record.needAverageCal;
        cell.arrivalTime = marker ? type : record.arrivalTime.toString(u"HH:mm"_s);
        if (!marker) {
            cell.departureTime = AttendanceFormatter::departureText(record);
        }
        cell.compactText = marker ? type : cell.departureTime;
        cell.details = marker ? type : cell.arrivalTime + u" — " + cell.departureTime;
        if (!marker && record.dayType != DayType::Automatic) {
            cell.details += u" · " + type;
        }
        if (cell.excludedFromTarget) {
            cell.details += u"\n不计入加班目标";
        }
        if (!marker && !pending) {
            cell.compactText = u"离"_s + record.departureTime.toString(u"HH:mm"_s);
            cell.details += u"\n抵扣前\n" + AttendanceFormatter::formatDailyResult(raw);
            if (meal) {
                cell.details += u"\n餐补";
            }
            if (m_hoursView->isChecked()) {
                const int minutes = result.actualWorkMinutes;
                cell.compactText = u"%1h%2"_s.arg(minutes / 60).arg(minutes % 60, 2, 10, QChar(48));
                const auto compact = [](int value) {
                    return u"%1:%2"_s.arg(value / 60).arg(value % 60, 2, 10, QChar(48));
                };
                cell.arrivalTime = compact(result.actualWorkMinutes);
                cell.departureTime = result.missingWorkMinutes ? u"缺"_s + compact(result.missingWorkMinutes)
                                     : result.overtimeMinutes  ? u"+"_s + compact(result.overtimeMinutes)
                                                               : u"达标"_s;
            }
        }
        if (record.nextDay) {
            cell.badge = u"次日"_s;
            if (!m_hoursView->isChecked()) {
                cell.departureTime = record.departureTime.toString(u"HH:mm"_s);
            }
        }
        if (!marker && record.dayType != DayType::Automatic) {
            cell.badge += type.left(2);
        }
        if (meal) {
            cell.badge += u"餐";
        }
        if (cell.excludedFromTarget) {
            cell.badge += u"不计";
        }
        QTextCharFormat format;
        using AttendanceTheme::DayTone;
        auto tone = DayTone::Normal;
        if (marker) {
            tone = DayTone::Marker;
        }
        else if (pending) {
            tone = DayTone::Pending;
        }
        else if (result.missingWorkMinutes) {
            tone = DayTone::Short;
        }
        else if (result.overtimeMinutes) {
            tone = DayTone::Extra;
        }
        format.setBackground(AttendanceTheme::attendanceBackground(calendarPalette, tone));
        format.setForeground(AttendanceTheme::attendanceForeground(calendarPalette, tone));
        dateFormats.insert(it.key(), format);
        attendanceData.insert(it.key(), cell);
    }

    m_calendar->replaceAttendanceData(std::move(attendanceData), dateFormats);
}

void AttendanceMainWindow::updateMonthlyStatistics()
{
    const QDate month(m_calendar->yearShown(), m_calendar->monthShown(), 1);
    m_monthlyReport =
        MonthlyStatisticsCalculator::buildReport(month,
                                                 m_visible.records,
                                                 m_visible.corruptDates,
                                                 { .mealEnabled = m_mealSubsidyEnabledCheckBox->isChecked(),
                                                   .offsetEnabled = m_overtimeOffsetsMissingWorkCheckBox->isChecked(),
                                                   .targetMinutesPerDay = m_targetMinutesPerDay });
    m_statistics->setReport(m_monthlyReport);
    m_today->refresh(currentGlobalSettings());
    updateCalendarAppearance();
}

void AttendanceMainWindow::scheduleMonthlyStatisticsUpdate()
{
    if (m_statisticsRefreshPending) {
        return;
    }

    m_statisticsRefreshPending = true;
    QTimer::singleShot(0, this, [this]() {
        if (!m_statisticsRefreshPending) {
            return;
        }

        m_statisticsRefreshPending = false;
        updateMonthlyStatistics();
    });
}

void AttendanceMainWindow::loadGlobalSettings()
{
    m_loadingSettings = true;
    QSettings settings;
    const AttendanceSettings::GlobalSettings globalSettings = AttendanceSettings::loadGlobalSettings(settings);
    const WorkSchedule& globalDefaults = globalSettings.schedule;

    m_globalWorkStartEdit->setTime(globalDefaults.workStartTime);
    m_globalWorkEndEdit->setTime(globalDefaults.workEndTime);
    m_globalLunchStartEdit->setTime(globalDefaults.lunchBreakStart);
    m_globalLunchEndEdit->setTime(globalDefaults.lunchBreakEnd);
    m_globalDinnerStartEdit->setTime(globalDefaults.dinnerBreakStart);
    m_globalDinnerEndEdit->setTime(globalDefaults.dinnerBreakEnd);
    m_mealSubsidyEnabledCheckBox->setChecked(globalSettings.mealSubsidyEnabled);
    m_globalMealSubsidyTimeEdit->setTime(globalDefaults.mealSubsidyTime);
    m_globalMealSubsidyTimeEdit->setEnabled(globalSettings.mealSubsidyEnabled);
    m_overtimeOffsetsMissingWorkCheckBox->setChecked(globalSettings.overtimeOffsetsMissingWork);
    m_targetMinutesPerDay = globalSettings.targetOvertimeMinutes;
    m_targetOvertimeHoursSpinBox->setValue(globalSettings.targetOvertimeMinutes / 60.0);
    m_loadingSettings = false;

    if (globalSettings.requiresRepair) {
        if (!saveGlobalSettings()) {
            showSettingsError(u"全局设置无法保存，请检查设置存储权限。"_s);
        }
    }
}

void AttendanceMainWindow::persistGlobalSettings()
{
    if (!saveGlobalSettings()) {
        showSettingsError(u"全局设置无法保存，请检查设置存储权限。"_s);
        return;
    }

    m_settingsButton->setText(u"全局设置"_s);
    m_settingsButton->setToolTip({ });
    m_globalSettingsStatusLabel->setText(u"已保存"_s);
}

void AttendanceMainWindow::flushPendingGlobalSettings()
{
    if (!m_globalSettingsSaveTimer || !m_globalSettingsSaveTimer->isActive()) {
        return;
    }

    m_globalSettingsSaveTimer->stop();
    persistGlobalSettings();
}

bool AttendanceMainWindow::saveGlobalSettings()
{
    QSettings settings;
    return AttendanceSettings::saveGlobalSettings(settings, currentGlobalSettings());
}

bool AttendanceMainWindow::migrateLegacyRecordsToCurrentSchedule()
{
    QSettings settings;
    return AttendanceSettings::migrateLegacyRecords(settings, currentSchedule());
}

WorkSchedule AttendanceMainWindow::currentSchedule() const
{
    WorkSchedule record;
    record.workStartTime = m_globalWorkStartEdit->time();
    record.workEndTime = m_globalWorkEndEdit->time();
    record.lunchBreakStart = m_globalLunchStartEdit->time();
    record.lunchBreakEnd = m_globalLunchEndEdit->time();
    record.dinnerBreakStart = m_globalDinnerStartEdit->time();
    record.dinnerBreakEnd = m_globalDinnerEndEdit->time();
    record.mealSubsidyTime = m_globalMealSubsidyTimeEdit->time();
    return record;
}

AttendanceSettings::GlobalSettings AttendanceMainWindow::currentGlobalSettings() const
{
    AttendanceSettings::GlobalSettings globalSettings;
    globalSettings.schedule = currentSchedule();
    globalSettings.mealSubsidyEnabled = m_mealSubsidyEnabledCheckBox->isChecked();
    globalSettings.overtimeOffsetsMissingWork = m_overtimeOffsetsMissingWorkCheckBox->isChecked();
    globalSettings.targetOvertimeMinutes = m_targetMinutesPerDay;
    return globalSettings;
}
