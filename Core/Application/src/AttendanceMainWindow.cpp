#include "Application/AttendanceMainWindow.h"
#include "Application/Theme.h"
#include "Attendance/MonthlyCsv.h"
#include "Attendance/AttendanceStatistics.h"
#include "Calendar/CalendarNavigationBar.h"
#include "Calendar/CustomCalendarWidget.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/GlobalSettingsDialog.h"
#include "Settings/TimeSettingDialog.h"
#include "Widgets/MonthlyStatisticsPanel.h"
#include "Widgets/TodayAttendancePanel.h"
#include "Widgets/AnnualStatisticsDialog.h"
#include "Widgets/AnomalyDialog.h"
#include "Widgets/BackupDialog.h"
#include "Widgets/BatchEditDialog.h"
#include "Widgets/PersonalDialog.h"
#include "Widgets/PlanningDialog.h"
#include "Widgets/RecordSearch.h"
#include "Widgets/ReportCharts.h"
#include "Widgets/WorkPolicyDialog.h"

#include <QApplication>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSizePolicy>
#include <QSplitter>
#include <QTextCharFormat>
#include <QTimer>

#include <optional>
#include <utility>

using namespace Qt::StringLiterals;

namespace {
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
        if (clickedWidget && !isOwnedBy(clickedWidget, m_calendar) && !isOwnedBy(clickedWidget, m_navigation)) {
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
    TimeSettingDialog dialog(date, m_settings->settings(), this);
    if (dialog.exec() == QDialog::Accepted) {
        reloadAttendance();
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
    auto* tools = new QPushButton(u"工具"_s);
    tools->setObjectName(u"attendanceTools"_s);
    auto* menu = new QMenu(tools);
    tools->setMenu(menu);
    toolbar->addWidget(tools);
    auto* planning = menu->addAction(u"月末目标与下班模拟"_s);
    planning->setObjectName(u"planning"_s);
    connect(planning, &QAction::triggered, this, [this]() {
        const QDate month(m_calendar->yearShown(), m_calendar->monthShown(), 1);
        PlanningDialog::open(this, month, m_settings->settings());
    });
    auto* review = menu->addAction(u"漏卡与考勤异常中心"_s);
    review->setObjectName(u"anomalies"_s);
    connect(review, &QAction::triggered, this, [this]() {
        const QDate month(m_calendar->yearShown(), m_calendar->monthShown(), 1);
        if (AnomalyDialog::open(this, month, m_settings->settings())) {
            reloadAttendance();
        }
    });
    auto* search = menu->addAction(u"搜索备注与标签…"_s);
    search->setObjectName(u"searchRecords"_s);
    search->setShortcut(QKeySequence::Find);
    addAction(search);
    connect(search, &QAction::triggered, this, [this] {
        const auto date = RecordSearch::choose(this, m_calendar->yearShown(), m_settings->settings().schedule);
        if (date.isValid()) {
            m_calendar->setSelectionMode(QCalendarWidget::SingleSelection);
            m_calendar->setSelectedDate(date);
            onDateClicked(date);
        }
    });
    auto* holidays = menu->addAction(u"导入节假日与调班…"_s);
    holidays->setObjectName(u"importCalendar"_s);
    connect(holidays, &QAction::triggered, this, [this]() {
        if (BatchEditDialog::importCalendar(this, m_settings->settings().schedule, m_batchAttendance)) {
            reloadAttendance();
        }
    });
    auto* importCsv = menu->addAction(u"导入外部考勤 CSV…"_s);
    importCsv->setObjectName(u"importAttendance"_s);
    connect(importCsv, &QAction::triggered, this, [this] {
        if (BatchEditDialog::importAttendance(this, m_batchAttendance)) {
            reloadAttendance();
        }
    });
    auto* personal = menu->addAction(u"作息模板与调休余额"_s);
    personal->setObjectName(u"personalPlan"_s);
    connect(personal, &QAction::triggered, this, [this]() {
        if (PersonalDialog::open(this)) {
            m_settings->reload();
            reloadAttendance();
        }
    });
    auto* policies = menu->addAction(u"周期排班、加班费与年假…"_s);
    policies->setObjectName(u"workPolicies"_s);
    connect(policies, &QAction::triggered, this, [this] {
        if (WorkPolicyDialog::open(this, QDate(m_calendar->yearShown(), m_calendar->monthShown(), 1))) {
            m_settings->reload();
            reloadAttendance();
        }
    });
    auto* batch = new QPushButton(u"批量编辑"_s);
    setButtonIcon(*batch, u"calendar-range");
    batch->setObjectName(u"batchEdit"_s);
    toolbar->addWidget(batch);
    auto* annual = new QPushButton(u"年度统计"_s);
    setButtonIcon(*annual, u"chart-column");
    annual->setObjectName(u"annualReport"_s);
    toolbar->addWidget(annual);
    auto* backup = new QPushButton(u"数据管理"_s);
    backup->setObjectName(u"manageData"_s);
    toolbar->addWidget(backup);
    connect(backup, &QPushButton::clicked, this, [this]() {
        if (BackupDialog::open(this)) {
            m_batchAttendance.clear();
            m_settings->reload();
            reloadAttendance();
        }
    });
    auto* settingsButton = new QPushButton(u"全局设置"_s);
    setButtonIcon(*settingsButton, u"settings");
    settingsButton->setObjectName(u"openSettings"_s);
    toolbar->addWidget(settingsButton);
    m_settings = new GlobalSettingsDialog(this);
    const auto showStatus = [settingsButton](const QString& error) {
        settingsButton->setText(error.isEmpty() ? u"全局设置"_s : u"设置异常"_s);
        settingsButton->setToolTip(error);
    };
    showStatus(m_settings->storageError());
    connect(m_settings, &GlobalSettingsDialog::storageErrorChanged, settingsButton, showStatus);
    connect(m_settings,
            &GlobalSettingsDialog::settingsChanged,
            this,
            &AttendanceMainWindow::scheduleMonthlyStatisticsUpdate);
    connect(settingsButton, &QPushButton::clicked, m_settings, &QDialog::open);
    mainLayout->addLayout(toolbar);
    connect(batch, &QPushButton::clicked, this, [this]() {
        const QDate first(m_calendar->yearShown(), m_calendar->monthShown(), 1);
        if (BatchEditDialog::open(this,
                                  first,
                                  m_settings->settings().schedule,
                                  m_batchAttendance,
                                  m_settings->settings().plan.cycle)) {
            reloadAttendance();
        }
    });
    connect(annual, &QPushButton::clicked, this, [this]() {
        AnnualStatisticsDialog::showYear(this, m_calendar->yearShown(), m_settings->settings());
    });

    auto* const splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(SectionGap);

    auto* const leftLayout = new QVBoxLayout();
    leftLayout->setContentsMargins(1, 1, 1, 1);
    leftLayout->setSpacing(0);

    m_today = new TodayAttendancePanel(this);
    mainLayout->addWidget(m_today);
    connect(m_today, &TodayAttendancePanel::recordChanged, this, &AttendanceMainWindow::reloadAttendance);
    connect(m_today, &TodayAttendancePanel::editRequested, this, &AttendanceMainWindow::onDateClicked);
    connect(m_today, &TodayAttendancePanel::activateRequested, this, &AttendanceMainWindow::raiseAndActivate);
    m_calendar = new CustomCalendarWidget();
    m_calendar->setLocale(QLocale::Chinese);
    m_calendar->setFirstDayOfWeek(Qt::Monday);
    m_calendar->setGridVisible(true);
    m_navigation = new CalendarNavigationBar(*m_calendar);
    connect(m_navigation, &CalendarNavigationBar::viewChanged, this, &AttendanceMainWindow::updateCalendarAppearance);
    leftLayout->addWidget(m_navigation);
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

    m_statistics = new MonthlyStatisticsPanel();
    splitter->addWidget(m_statistics);
    connect(m_statistics, &MonthlyStatisticsPanel::editRequested, this, &AttendanceMainWindow::onDateClicked);
    connect(m_statistics, &MonthlyStatisticsPanel::exportRequested, this, &AttendanceMainWindow::exportMonthlyCsv);
    connect(m_statistics, &MonthlyStatisticsPanel::planningRequested, planning, &QAction::trigger);
    connect(m_statistics, &MonthlyStatisticsPanel::reviewRequested, review, &QAction::trigger);
    connect(m_statistics, &MonthlyStatisticsPanel::chartsRequested, this, [this] {
        ReportCharts::open(this, m_monthlyReport.month, m_settings->settings(), false);
    });

    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 640, 300 });

    mainLayout->addWidget(splitter, 1);

    connect(m_calendar, &QCalendarWidget::clicked, this, &AttendanceMainWindow::onDateClicked);
    connect(m_calendar, &CustomCalendarWidget::editRequested, this, &AttendanceMainWindow::onDateClicked);
    connect(m_calendar, &QCalendarWidget::currentPageChanged, this, &AttendanceMainWindow::onMonthChanged);
    connect(m_calendar, &CustomCalendarWidget::deleteRequested, this, &AttendanceMainWindow::onDeleteRequested);
    reloadAttendance();
}

void AttendanceMainWindow::deleteAttendanceRecord(const QDate& date)
{
    QSettings settings;
    if (!AttendanceSettings::removeRecord(settings, date)) {
        QMessageBox::warning(this, u"删除失败"_s, u"考勤记录无法删除，请检查设置存储权限。"_s);
        return;
    }

    reloadAttendance();
}

void AttendanceMainWindow::reloadAttendance()
{
    m_today->refresh(m_settings->settings());
    m_statisticsRefreshPending = false;
    reloadMonthData();
}

void AttendanceMainWindow::reloadMonthData()
{
    const auto first = m_calendar->firstGridDate();
    m_visible = AttendanceSettings::loadRange(QSettings { },
                                              qMax(first, m_calendar->minimumDate()),
                                              qMin(first.addDays(41), m_calendar->maximumDate()),
                                              m_settings->settings().schedule);
    updateMonthlyStatistics();
}

void AttendanceMainWindow::exportMonthlyCsv()
{
    reloadMonthData();
    const QDate month = m_monthlyReport.month;
    const auto full = u"完整 CSV（含备注、标签及分段详情） (*.csv)"_s;
    QFileDialog dialog(this, u"导出月度考勤"_s);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilters({ u"脱敏 CSV（不含备注、标签及分段详情） (*.csv)"_s, full });
    dialog.setDefaultSuffix(u"csv"_s);
    dialog.selectFile(u"考勤-%1.csv"_s.arg(month.toString(u"yyyy-MM"_s)));
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto report = MonthlyCsv::render(m_monthlyReport,
                                           dialog.selectedNameFilter() == full ? MonthlyCsv::DetailMode::Full
                                                                               : MonthlyCsv::DetailMode::Redacted);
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
    const auto rules = m_settings->settings().monthlyRules();
    for (const auto& [date, record] : m_visible.records.asKeyValueRange()) {
        auto cell = CalendarPresentation::describe(record, rules, m_navigation->showsHours());
        QTextCharFormat format;
        format.setBackground(AttendanceTheme::attendanceBackground(calendarPalette, cell.tone));
        format.setForeground(AttendanceTheme::attendanceForeground(calendarPalette, cell.tone));
        dateFormats.insert(date, format);
        attendanceData.insert(date, std::move(cell));
    }

    for (const auto date : m_visible.corruptDates) {
        CalendarAttendanceData cell;
        cell.tone = AttendanceTheme::DayTone::Pending;
        cell.primary = cell.compact = u"损坏"_s;
        cell.badge = u"!"_s;
        cell.details = u"无法读取，原始数据已保留。请先核对备份。"_s;
        auto& format = dateFormats[date];
        format.setBackground(AttendanceTheme::attendanceBackground(calendarPalette, cell.tone));
        format.setForeground(AttendanceTheme::attendanceForeground(calendarPalette, cell.tone));
        attendanceData.insert(date, cell);
    }
    const auto& settings = m_settings->settings();
    const auto first = m_calendar->firstGridDate();
    for (int i = 0; i < 42; ++i) {
        const auto date = first.addDays(i);
        if (!settings.plan.cycle.covers(date) || attendanceData.contains(date)) {
            continue;
        }
        const auto shift = AttendanceRecords::planned(date, settings.schedule, settings.plan.cycle);
        auto& cell = attendanceData[date];
        cell.canDelete = false;
        cell.tone = AttendanceTheme::DayTone::Marker;
        cell.primary = cell.compact =
            shift.dayType == DayType::Rest ? u"排休"_s : u"班 "_s + shift.arrivalTime.toString(u"HH:mm"_s);
        cell.details = shift.dayType == DayType::Rest
                           ? u"周期排班 · 休息"_s
                           : u"周期排班 · %1–%2（非打卡）"_s.arg(shift.arrivalTime.toString(u"HH:mm"_s),
                                                                 shift.departureTime.toString(u"HH:mm"_s));
    }
    for (const auto& [date, reasons] : m_issues.asKeyValueRange()) {
        auto& cell = attendanceData[date];
        if (!m_visible.records.contains(date)) {
            cell.canDelete = false;
            if (!m_visible.corruptDates.contains(date)) {
                cell.primary = cell.compact = u"漏卡"_s;
                cell.tone = AttendanceTheme::DayTone::Short;
            }
        }
        cell.attention = true;
        cell.details = (cell.details + u'\n' + reasons.join(u'\n')).trimmed();
    }
    m_calendar->replaceAttendanceData(std::move(attendanceData), dateFormats);
}

void AttendanceMainWindow::updateMonthlyStatistics()
{
    const QDate month(m_calendar->yearShown(), m_calendar->monthShown(), 1);
    const auto& settings = m_settings->settings();
    m_monthlyReport = AttendanceStatistics::buildMonthlyReport(month,
                                                               m_visible.records,
                                                               m_visible.corruptDates,
                                                               settings.monthlyRules());
    m_statistics->setReport(m_monthlyReport);
    const auto today = QDate::currentDate();
    m_issues = AnomalyDialog::issues(m_visible, month, today, settings.plan.cycle);
    int missing = 0;
    for (const auto& date : m_issues.keys()) {
        const auto day = m_visible.records.constFind(date);
        if (!m_visible.corruptDates.contains(date) &&
            (day == m_visible.records.cend() || day->state == RecordState::Marker)) {
            ++missing;
        }
    }
    const bool reliable = !m_monthlyReport.totals.unreadableDays;
    m_statistics->setOutlook(
        static_cast<int>(m_issues.size()),
        missing,
        reliable ? AttendanceStatistics::planMonth(m_monthlyReport, today, settings.schedule, settings.plan.cycle)
                 : MonthPlan { },
        reliable);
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
        m_today->refresh(m_settings->settings());
        updateMonthlyStatistics();
    });
}
