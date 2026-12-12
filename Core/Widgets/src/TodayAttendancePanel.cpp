#include "Widgets/TodayAttendancePanel.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include <QApplication>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace AttendanceFormatter;

TodayAttendancePanel::TodayAttendancePanel(QWidget* parent) :
    QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    auto* row = new QHBoxLayout();
    m_status = new QLabel();
    m_status->setObjectName(u"todayStatus"_s);
    m_status->setWordWrap(true);
    row->addWidget(m_status, 1);
    m_start = new QPushButton(u"上班打卡"_s);
    m_start->setObjectName(u"punchIn"_s);
    m_end = new QPushButton(u"下班打卡"_s);
    m_end->setObjectName(u"punchOut"_s);
    auto* edit = new QPushButton(u"修改"_s);
    edit->setObjectName(u"editToday"_s);
    row->addWidget(m_start);
    row->addWidget(m_end);
    row->addWidget(edit);
    layout->addLayout(row);
    m_projection = new QLabel();
    m_projection->setWordWrap(true);
    m_projection->setObjectName(u"todayProjection"_s);
    m_projection->setProperty("statisticsRole", u"metric"_s);
    layout->addWidget(m_projection);
    connect(m_start, &QPushButton::clicked, this, [this]() { punch(true); });
    connect(m_end, &QPushButton::clicked, this, [this]() { punch(false); });
    connect(edit, &QPushButton::clicked, this, [this]() { emit editRequested(m_date); });
    if (QSystemTrayIcon::isSystemTrayAvailable() && !qApp->windowIcon().isNull()) {
        setupTray();
    }
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this]() {
        if (QDate::currentDate() != m_lastDate) {
            emit recordChanged();
        }
        else {
            refresh(m_settings);
        }
    });
    timer->start(15000);
}

void TodayAttendancePanel::setupTray()
{
    m_tray = new QSystemTrayIcon(qApp->windowIcon(), this);
    auto* menu = new QMenu(this);
    menu->addAction(u"打开考勤日历"_s, this, &TodayAttendancePanel::activateRequested);
    m_startAction = menu->addAction(u"上班打卡"_s, m_start, &QPushButton::click);
    m_endAction = menu->addAction(u"下班打卡"_s, m_end, &QPushButton::click);
    menu->addSeparator();
    m_reminders = menu->addAction(u"上下班及餐补提醒"_s);
    m_reminders->setCheckable(true);
    m_reminders->setChecked(QSettings().value(u"tray/reminders"_s, false).toBool());
    connect(m_reminders, &QAction::toggled, this, [this](bool enabled) {
        QSettings settings;
        settings.setValue(u"tray/reminders"_s, enabled);
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            QMessageBox::warning(this, u"提醒"_s, u"提醒设置未能保存。"_s);
        }
    });
    menu->addAction(u"隐藏到托盘"_s, this, [this]() {
        if (!QApplication::activeModalWidget()) {
            window()->hide();
        }
    });
    menu->addAction(u"退出"_s, this, [this]() {
        if (!QApplication::activeModalWidget()) {
            QApplication::quit();
        }
    });
    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            emit activateRequested();
        }
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, &TodayAttendancePanel::activateRequested);
    m_tray->show();
}

void TodayAttendancePanel::punch(bool entering)
{
    if (QApplication::activeModalWidget()) {
        return;
    }
    QSettings store;
    const auto now = QDateTime::currentDateTime();
    const bool success = entering ? now.date() == m_date && AttendanceSettings::punchIn(store, now, m_settings.schedule)
                                  : AttendanceSettings::punchOut(store, m_date, now);
    if (!success) {
        emit activateRequested();
        QMessageBox::warning(this, u"打卡未保存"_s, u"请检查当日记录及存储权限。班次需在 1 分钟到 24 小时之间。"_s);
    }
    emit recordChanged();
    if (success && m_tray && !window()->isActiveWindow()) {
        m_tray->showMessage(u"打卡已保存"_s, m_status->text());
    }
}

void TodayAttendancePanel::remind(QDateTime now, const AttendanceRecord& record, bool missing)
{
    if (!m_reminders || !m_reminders->isChecked() || m_date != now.date()) {
        return;
    }
    const auto& schedule = record.schedule;
    const auto notify = [&](QDate& last, QTime time, const QString& text) {
        if (last != m_date && now.time() >= time && time.secsTo(now.time()) < 300) {
            last = m_date;
            m_tray->showMessage(u"考勤提醒"_s, text);
        }
    };
    if (missing && isWorkday(m_date, record.dayType)) {
        notify(m_remindedStart, schedule.workStartTime, u"今天还未打上班卡"_s);
    }
    if (record.state == RecordState::Pending) {
        notify(m_remindedEnd, schedule.workEndTime, u"已到下班时间，离开时记得打卡"_s);
        if (m_settings.mealSubsidyEnabled) {
            notify(m_remindedMeal, schedule.mealSubsidyTime, u"已达到餐补时间"_s);
        }
    }
}

void TodayAttendancePanel::refresh(const AttendanceSettings::GlobalSettings& settings)
{
    m_settings = settings;
    QSettings store;
    const auto now = QDateTime::currentDateTime();
    const QTime minute(now.time().hour(), now.time().minute());
    m_lastDate = now.date();
    m_date = now.date();
    auto stored = AttendanceSettings::loadRecord(store, m_date, settings.schedule);
    if ((!stored && stored.error() == AttendanceSettings::RecordReadError::Missing) ||
        (stored && stored->state == RecordState::Marker)) {
        const auto yesterday = AttendanceSettings::loadRecord(store, m_date.addDays(-1), settings.schedule);
        if (yesterday && yesterday->state == RecordState::Pending && minute <= yesterday->arrivalTime) {
            stored = yesterday;
            m_date = m_date.addDays(-1);
        }
    }
    const bool corrupt = !stored && stored.error() != AttendanceSettings::RecordReadError::Missing;
    auto day = stored.value_or(AttendanceSettings::createRecord(m_date, settings.schedule));
    const bool missing = !stored || day.state == RecordState::Marker;
    const bool pending = day.state == RecordState::Pending;
    const bool overnight = m_date != now.date();
    m_start->setEnabled(missing && !corrupt && day.dayType != DayType::Leave &&
                        WorkTimeCalculator::hasValidSchedule(settings.schedule));
    m_end->setEnabled(pending && (overnight || minute > day.arrivalTime));
    m_end->setText(overnight ? u"昨日下班"_s : u"下班打卡"_s);
    QString status = overnight ? u"昨日  "_s : u"今日  "_s;
    QStringList guidance;
    if (corrupt) {
        status += u"记录无法读取"_s;
    }
    else if (missing) {
        status += stored ? dayTypeName(day.dayType) : u"未打卡"_s;
    }
    else {
        status += day.arrivalTime.toString(u"HH:mm"_s) + u" · " + departureText(day);
        if (pending) {
            const MonthlyRules rules { settings.mealSubsidyEnabled,
                                       settings.overtimeOffsetsMissingWork,
                                       settings.targetOvertimeMinutes };
            const auto others = AttendanceSettings::loadMonth(store, m_date, settings.schedule, m_date);
            const bool incomplete = !others.corruptDates.isEmpty();
            const auto totals =
                MonthlyStatisticsCalculator::buildReport(m_date, others.records, others.corruptDates, rules).totals;
            const auto forecast = MonthlyStatisticsCalculator::forecast(day, totals, rules);
            if (!day.allWorkIsOvertime) {
                guidance << u"满标准时长 %1"_s.arg(forecastTime(forecast.standard));
            }
            if (rules.targetMinutesPerDay) {
                guidance << u"当日目标 %1"_s.arg(forecastTime(forecast.dailyTarget));
                if (day.needAverageCal || totals.workDays) {
                    guidance << u"月均达标 %1"_s.arg(incomplete ? u"数据不全"_s : forecastTime(forecast.monthlyTarget));
                }
            }
            if (rules.mealEnabled) {
                guidance << u"餐补 %1"_s.arg(day.schedule.mealSubsidyTime.toString(u"HH:mm"_s));
            }
            day.state = RecordState::Complete;
            day.departureTime = minute;
            day.nextDay = overnight;
        }
        status += u"  ·  " + formatMinutes(WorkTimeCalculator::calculateWorkTimeResult(day).actualWorkMinutes);
    }
    m_status->setText(status);
    m_projection->setText(guidance.join(u"   "));
    m_projection->setVisible(!guidance.isEmpty());
    if (m_tray) {
        m_tray->setToolTip(status);
        m_startAction->setEnabled(m_start->isEnabled());
        m_endAction->setEnabled(m_end->isEnabled());
        m_endAction->setText(m_end->text());
        if (!corrupt) {
            remind(now, stored.value_or(day), missing);
        }
    }
}
