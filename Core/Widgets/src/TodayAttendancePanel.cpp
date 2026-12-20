#include "Widgets/TodayAttendancePanel.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include "Widgets/ShiftWarnings.h"
#include <QApplication>
#include <QLabel>
#include <QLocale>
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
    setObjectName(u"todayPanel"_s);
    setAttribute(Qt::WA_StyledBackground);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(AttendanceTheme::Margin,
                               AttendanceTheme::Gap,
                               AttendanceTheme::SectionGap,
                               AttendanceTheme::Gap);
    layout->setSpacing(AttendanceTheme::SmallGap);
    auto* row = new QHBoxLayout();
    row->setSpacing(AttendanceTheme::SectionGap);
    m_dateLabel = new QLabel();
    m_dateLabel->setObjectName(u"todayDate"_s);
    row->addWidget(m_dateLabel);
    m_status = new QLabel();
    m_status->setObjectName(u"todayStatus"_s);
    row->addWidget(m_status, 0, Qt::AlignVCenter);
    m_shiftDetails = new QLabel();
    m_shiftDetails->setObjectName(u"todayShiftDetails"_s);
    m_shiftDetails->setWordWrap(true);
    row->addWidget(m_shiftDetails, 1);
    m_start = new QPushButton(u"上班打卡"_s);
    m_start->setObjectName(u"punchIn"_s);
    m_end = new QPushButton(u"下班打卡"_s);
    m_end->setObjectName(u"punchOut"_s);
    auto* edit = new QPushButton(u"修改"_s);
    edit->setObjectName(u"editToday"_s);
    edit->setAccessibleName(u"修改今日考勤"_s);
    edit->setProperty("role", u"ghost"_s);
    AttendanceTheme::setButtonIcon(*edit, u"pencil");
    m_start->setProperty("role", u"primary"_s);
    m_end->setProperty("role", u"primary"_s);
    AttendanceTheme::setButtonIcon(*m_start, u"log-in");
    AttendanceTheme::setButtonIcon(*m_end, u"log-out");
    row->addWidget(edit);
    row->addWidget(m_start);
    row->addWidget(m_end);
    layout->addLayout(row);
    auto* yesterdayRow = new QHBoxLayout();
    yesterdayRow->setSpacing(AttendanceTheme::SectionGap);
    m_yesterdayStatus = new QLabel();
    m_yesterdayStatus->setWordWrap(true);
    m_yesterdayEnd = new QPushButton(u"昨日下班"_s);
    m_yesterdayEnd->setObjectName(u"punchOutYesterday"_s);
    m_yesterdayEdit = new QPushButton(u"修改"_s);
    m_yesterdayEdit->setObjectName(u"editYesterday"_s);
    m_yesterdayEdit->setAccessibleName(u"修改昨日考勤"_s);
    m_yesterdayEdit->setProperty("role", u"ghost"_s);
    AttendanceTheme::setButtonIcon(*m_yesterdayEdit, u"pencil");
    AttendanceTheme::setButtonIcon(*m_yesterdayEnd, u"log-out");
    yesterdayRow->addWidget(m_yesterdayStatus, 1);
    yesterdayRow->addWidget(m_yesterdayEdit);
    yesterdayRow->addWidget(m_yesterdayEnd);
    layout->addLayout(yesterdayRow);
    m_projection = new QLabel();
    m_projection->setWordWrap(true);
    m_projection->setObjectName(u"todayProjection"_s);
    m_projection->setProperty("statisticsRole", u"metric"_s);
    auto* outlook = new QHBoxLayout();
    m_countdown = new QLabel();
    m_countdown->setObjectName(u"departureCountdown"_s);
    m_countdown->setAccessibleName(u"下班倒计时"_s);
    outlook->addWidget(m_countdown);
    outlook->addWidget(m_projection, 1);
    layout->addLayout(outlook);
    connect(m_start, &QPushButton::clicked, this, [this]() { punch(Punch::Start); });
    connect(m_end, &QPushButton::clicked, this, [this]() { punch(Punch::End); });
    connect(m_yesterdayEnd, &QPushButton::clicked, this, [this]() { punch(Punch::EndYesterday); });
    connect(m_yesterdayEdit, &QPushButton::clicked, this, [this]() { emit editRequested(m_date.addDays(-1)); });
    connect(edit, &QPushButton::clicked, this, [this]() { emit editRequested(m_date); });
    if (QSystemTrayIcon::isSystemTrayAvailable() && !qApp->windowIcon().isNull()) {
        setupTray();
    }
    auto* timer = new QTimer(this);
    timer->setObjectName(u"shiftClock"_s);
    connect(timer, &QTimer::timeout, this, [this]() {
        const auto now = QDateTime::currentDateTime();
        if (now.date() != m_date) {
            emit recordChanged();
        }
        else {
            updateClock(now);
        }
    });
    timer->start(15000);
}

void TodayAttendancePanel::refresh(const AttendanceSettings::GlobalSettings& settings)
{
    m_settings = settings;
    QSettings store;
    if (m_reminders) {
        const QSignalBlocker blocker(m_reminders);
        m_reminders->setChecked(store.value(u"tray/reminders"_s, false).toBool());
    }
    const auto now = QDateTime::currentDateTime();
    m_date = now.date();
    m_dateLabel->setText(QLocale(QLocale::Chinese).toString(m_date, u"今日  M月d日 ddd"_s));
    m_today = AttendanceSettings::loadRecord(store, m_date, settings.schedule);
    m_yesterday = AttendanceSettings::loadRecord(store, m_date.addDays(-1), settings.schedule);

    const bool pending = m_today && m_today->state == RecordState::Pending;
    const bool yesterdayPending = m_yesterday && m_yesterday->state == RecordState::Pending;
    m_projection->clear();
    m_milestones.clear();
    m_unreachable = false;
    if (pending || yesterdayPending) {
        const auto& shift = pending ? *m_today : *m_yesterday;
        const QDate date = pending ? m_date : m_date.addDays(-1);
        const auto rules = settings.monthlyRules();
        const auto others = AttendanceSettings::loadMonth(store, date, settings.schedule, date);
        const auto totals =
            AttendanceStatistics::buildMonthlyReport(date, others.records, others.corruptDates, rules).totals;
        const auto forecast = AttendanceStatistics::forecast(shift, totals, rules);
        const auto add = [this](std::optional<int> minute, const QString& label) {
            if (minute) {
                if (!m_milestones.contains(*minute)) {
                    m_milestones.insert(*minute, label);
                }
            }
            else {
                m_unreachable = true;
            }
        };
        if (!shift.allWorkIsOvertime) {
            add(forecast.standard, u"满标准"_s);
        }
        if (rules.targetMinutesPerDay > 0) {
            add(forecast.dailyTarget, u"当日目标"_s);
            if (forecast.targetDays && others.corruptDates.isEmpty()) {
                add(forecast.monthlyTarget, u"月均达标"_s);
            }
        }
        auto guidance = forecastGuidance(shift, forecast, rules, !others.corruptDates.isEmpty());
        if (yesterdayPending && !guidance.isEmpty()) {
            guidance.prepend(pending ? u"今日班次"_s : u"昨日班次"_s);
        }
        m_projection->setText(guidance.join(u"   "));
    }
    updateClock(now);
}

void TodayAttendancePanel::updateClock(QDateTime now)
{
    const auto& stored = m_today;
    const auto& yesterday = m_yesterday;
    const auto& settings = m_settings;
    const QTime minute(now.time().hour(), now.time().minute());
    const bool yesterdayPending = yesterday && yesterday->state == RecordState::Pending;
    const int clock = minute.msecsSinceStartOfDay() / 60000;
    const bool withinDay = yesterdayPending && minute <= yesterday->arrivalTime;
    const bool canEndYesterday =
        withinDay && (yesterday->details.gaps.isEmpty() || clock + 1440 > yesterday->details.gaps.last().end);
    m_yesterdayStatus->setVisible(yesterdayPending);
    m_yesterdayEnd->setVisible(yesterdayPending);
    m_yesterdayEdit->setVisible(yesterdayPending);
    m_yesterdayEnd->setEnabled(canEndYesterday);
    if (yesterdayPending) {
        QString text = u"昨日  %1 · 待下班"_s.arg(yesterday->arrivalTime.toString(u"HH:mm"_s));
        if (withinDay) {
            text += u"  ·  " + formatMinutes(WorkTimeCalculator::workedUntil(*yesterday, clock + 1440));
        }
        else {
            text += u"  ·  已超 24 小时";
        }
        m_yesterdayStatus->setText(text);
    }

    const bool corrupt = !stored && stored.error() != AttendanceSettings::RecordReadError::Missing;
    auto day = AttendanceRecords::planned(m_date, settings.schedule, settings.plan.cycle, stored ? &*stored : nullptr);
    const bool missing = !stored || day.state == RecordState::Marker;
    const bool pending = day.state == RecordState::Pending;
    const bool resume = stored && day.state == RecordState::Complete && !day.nextDay && minute > day.departureTime &&
                        day.details.gaps.size() < DayDetails::MaxIntervals;
    m_start->setText(resume ? u"再次上班"_s : u"上班打卡"_s);
    m_start->setEnabled(resume || (missing && !corrupt && day.dayType != DayType::Leave &&
                                   WorkTimeCalculator::hasValidSchedule(day.schedule)));
    const bool returned = day.details.gaps.isEmpty() || clock > day.details.gaps.last().end;
    m_end->setEnabled(pending && minute > day.arrivalTime && returned);
    m_start->setVisible(m_start->isEnabled());
    m_end->setVisible(pending);
    m_end->setToolTip(m_end->isEnabled() ? QString() : u"下班时间须晚于上班时间"_s);
    using AttendanceTheme::DayTone;
    DayTone tone = DayTone::Marker;
    QString status;
    QString details;
    if (corrupt) {
        status = u"记录无法读取"_s;
        tone = DayTone::Pending;
    }
    else if (missing) {
        status = stored ? dayTypeName(day.dayType) : day.dayType == DayType::Rest ? u"排休"_s : u"未打卡"_s;
        if (m_start->isEnabled() && isWorkday(m_date, day.dayType)) {
            details = (settings.plan.cycle.covers(m_date) ? u"排班  %1 – %2"_s : u"默认作息  %1 – %2"_s)
                          .arg(day.schedule.workStartTime.toString(u"HH:mm"_s),
                               day.schedule.workEndTime.toString(u"HH:mm"_s));
        }
    }
    else {
        status = pending ? u"待下班"_s : u"已下班"_s;
        tone = pending ? DayTone::Pending : DayTone::Normal;
        const auto arrival = day.arrivalTime.toString(u"HH:mm"_s);
        details = pending ? arrival + u" 上班" : arrival + u" – " + departureText(day);
        if (!day.details.gaps.isEmpty()) {
            details += u" · %1 段"_s.arg(day.details.gaps.size() + 1);
        }
        const int worked = pending ? WorkTimeCalculator::workedUntil(day, clock)
                                   : WorkTimeCalculator::calculateWorkTimeResult(day).actualWorkMinutes;
        details += u"   ·   工时 " + formatMinutes(worked);
    }
    m_status->setText(status);
    AttendanceTheme::setStyleProperty(*m_status, "dayTone", static_cast<int>(tone));
    m_shiftDetails->setText(details);
    m_projection->setVisible((pending || canEndYesterday) && !m_projection->text().isEmpty());
    const auto milestone = m_milestones.upperBound(clock + (pending ? 0 : 1440));
    const bool reached = milestone == m_milestones.cend();
    m_countdown->setVisible((pending || canEndYesterday) && (!m_milestones.isEmpty() || m_unreachable));
    m_countdown->setText(
        reached ? (m_unreachable ? u"24 小时内不可达"_s : u"已达下班目标"_s)
                : u"距%1 %2"_s.arg(milestone.value(), formatMinutes(milestone.key() - clock - (pending ? 0 : 1440))));
    AttendanceTheme::setTone(*m_countdown, reached ? (m_unreachable ? u"warning" : u"positive") : u"neutral");
    if (m_tray) {
        m_tray->setToolTip((u"今日  "_s + status + u"  " + details).trimmed());
        m_startAction->setText(m_start->text());
        m_startAction->setEnabled(m_start->isEnabled());
        m_endAction->setEnabled(m_end->isEnabled());
        m_yesterdayEndAction->setVisible(canEndYesterday);
        if (!corrupt) {
            remind(now, pending ? *stored : day, missing);
        }
    }
}

void TodayAttendancePanel::setupTray()
{
    m_tray = new QSystemTrayIcon(qApp->windowIcon(), this);
    auto* menu = new QMenu(this);
    menu->addAction(u"打开考勤日历"_s, this, &TodayAttendancePanel::activateRequested);
    m_startAction = menu->addAction(u"上班打卡"_s, m_start, &QPushButton::click);
    m_endAction = menu->addAction(u"下班打卡"_s, m_end, &QPushButton::click);
    m_yesterdayEndAction = menu->addAction(m_yesterdayEnd->text(), m_yesterdayEnd, &QPushButton::click);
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

void TodayAttendancePanel::punch(Punch action)
{
    if (QApplication::activeModalWidget()) {
        return;
    }
    QSettings store;
    const auto now = QDateTime::currentDateTime();
    const QDate date = action == Punch::EndYesterday ? m_date.addDays(-1) : m_date;
    bool cancelled = false;
    const auto confirm = [&](const QList<ShiftOverlap>& overlaps) {
        emit activateRequested();
        cancelled = !ShiftWarnings::confirm(this, overlaps);
        return !cancelled;
    };
    bool success = false;
    if (action == Punch::Start && now.date() == date) {
        success = m_today && m_today->state == RecordState::Complete
                      ? AttendanceSettings::resume(store, now, confirm)
                      : AttendanceSettings::punchIn(store, now, m_settings.schedule, confirm, m_settings.plan.cycle);
    }
    else if (action != Punch::Start) {
        success = AttendanceSettings::punchOut(store, date, now, confirm);
    }
    if (!success && !cancelled) {
        emit activateRequested();
        QMessageBox::warning(this, u"打卡未保存"_s, u"请检查当日记录及存储权限。班次需在 1 分钟到 24 小时之间。"_s);
    }
    emit recordChanged();
    if (success && m_tray && !window()->isActiveWindow()) {
        const auto message =
            date == now.date() ? m_tray->toolTip() : u"昨日下班 · %1"_s.arg(now.time().toString(u"HH:mm"_s));
        m_tray->showMessage(u"打卡已保存"_s, message);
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
