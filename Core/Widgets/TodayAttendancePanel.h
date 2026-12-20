#pragma once
#include "Settings/AttendanceSettings.h"
#include <QWidget>

class QLabel;
class QPushButton;
class QSystemTrayIcon;

class TodayAttendancePanel final : public QWidget {
    Q_OBJECT
public:
    explicit TodayAttendancePanel(QWidget* parent = nullptr);
    void refresh(const AttendanceSettings::GlobalSettings& settings);
signals:
    void recordChanged();
    void editRequested(QDate date);
    void activateRequested();

private:
    void updateClock(const QDateTime& now);
    void setupTray();
    enum class Punch
    {
        Start,
        End,
        EndYesterday
    };
    void punch(Punch action);
    void remind(const QDateTime& now, const AttendanceRecord& record, bool missing);

    AttendanceSettings::GlobalSettings m_settings;
    AttendanceSettings::RecordReadResult m_today;
    AttendanceSettings::RecordReadResult m_yesterday;
    QLabel* m_dateLabel;
    QLabel* m_status;
    QLabel* m_shiftDetails;
    QLabel* m_projection;
    QLabel* m_countdown;
    QMap<int, QString> m_milestones;
    bool m_unreachable = false;
    QPushButton* m_start;
    QPushButton* m_end;
    QLabel* m_yesterdayStatus;
    QPushButton* m_yesterdayEnd;
    QPushButton* m_yesterdayEdit;
    QSystemTrayIcon* m_tray = nullptr;
    QAction* m_reminders = nullptr;
    QAction* m_startAction = nullptr;
    QAction* m_endAction = nullptr;
    QAction* m_yesterdayEndAction = nullptr;
    QDate m_date;
    QDate m_remindedStart;
    QDate m_remindedEnd;
    QDate m_remindedMeal;
};
