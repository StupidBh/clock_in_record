#pragma once
#include "Attendance/AttendanceStatistics.h"
#include "Settings/AttendanceSettings.h"
#include "Settings/BatchAttendance.h"

#include <QDate>
#include <QMainWindow>

class CalendarNavigationBar;
class CustomCalendarWidget;
class GlobalSettingsDialog;
class MonthlyStatisticsPanel;
class QHBoxLayout;
class QPushButton;
class TodayAttendancePanel;

class AttendanceMainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit AttendanceMainWindow(QWidget* parent = nullptr);

    void raiseAndActivate();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

private slots:
    void onDateClicked(const QDate& date);
    void onMonthChanged(int year, int month);
    void onDeleteRequested(const QDate& date);

private:
    [[nodiscard]] QDate shownMonth() const;
    [[nodiscard]] QPushButton* createToolsButton();
    [[nodiscard]] QHBoxLayout* createToolbar();
    [[nodiscard]] QWidget* createCalendarPanel();
    void setupUi();
    void reloadAttendance();
    void reloadMonthData();
    void exportMonthlyCsv();
    void updateCalendarAppearance();
    void updateMonthlyStatistics();
    void scheduleMonthlyStatisticsUpdate();

    CustomCalendarWidget* m_calendar = nullptr;
    MonthlyStatisticsPanel* m_statistics = nullptr;
    TodayAttendancePanel* m_today = nullptr;
    CalendarNavigationBar* m_navigation = nullptr;
    GlobalSettingsDialog* m_settings = nullptr;
    AttendanceSettings::RecordRange m_visible;
    MonthlyReport m_monthlyReport;
    QMap<QDate, QStringList> m_issues;
    BatchAttendance m_batchAttendance;
    bool m_monthRefreshPending = false;
    bool m_statisticsRefreshPending = false;
};
