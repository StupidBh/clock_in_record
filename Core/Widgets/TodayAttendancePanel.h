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
    void setupTray();
    void punch(bool entering);
    void remind(QDateTime now, const AttendanceRecord& record, bool missing);
    AttendanceSettings::GlobalSettings m_settings;
    QLabel* m_status;
    QLabel* m_projection;
    QPushButton* m_start;
    QPushButton* m_end;
    QSystemTrayIcon* m_tray = nullptr;
    QAction* m_reminders = nullptr;
    QAction* m_startAction = nullptr;
    QAction* m_endAction = nullptr;
    QDate m_date;
    QDate m_lastDate;
    QDate m_remindedStart;
    QDate m_remindedEnd;
    QDate m_remindedMeal;
};
