#pragma once
#include "Attendance/MonthlyStatisticsCalculator.h"
#include "Settings/AttendanceSettings.h"

#include <QDate>
#include <QMainWindow>
#include <QMap>
#include <QSet>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTimer;
class QTimeEdit;
class CalendarNavigationBar;
class CustomCalendarWidget;
class MonthlyStatisticsPanel;
class TodayAttendancePanel;

// 主窗口
class AttendanceMainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit AttendanceMainWindow(QWidget* parent = nullptr);
    ~AttendanceMainWindow() override;

    void raiseAndActivate();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

private slots:
    void onDateClicked(const QDate& date);
    void onMonthChanged(int year, int month);
    void onDeleteRequested(const QDate& date);
    void onGlobalSettingsChanged();

private:
    void setupUi();
    void setupSettingsDialog();
    bool updateSettingsValidation();
    void showSettingsError(const QString& message);

    void deleteAttendanceRecord(const QDate& date);
    void reloadMonthData();
    void exportMonthlyCsv();
    void updateCalendarAppearance();
    void updateMonthlyStatistics();
    void scheduleMonthlyStatisticsUpdate();
    void loadGlobalSettings();
    void persistGlobalSettings();
    void flushPendingGlobalSettings();
    [[nodiscard]] bool saveGlobalSettings();
    [[nodiscard]] bool migrateLegacyRecordsToCurrentSchedule();
    [[nodiscard]] WorkSchedule currentSchedule() const;
    [[nodiscard]] AttendanceSettings::GlobalSettings currentGlobalSettings() const;

    CustomCalendarWidget* m_calendar = nullptr;
    MonthlyStatisticsPanel* m_statistics = nullptr;
    TodayAttendancePanel* m_today = nullptr;
    CalendarNavigationBar* m_navigation = nullptr;
    QLabel* m_globalSettingsStatusLabel = nullptr;
    QLabel* m_globalSettingsErrorLabel = nullptr;
    QPushButton* m_settingsButton = nullptr;
    QLabel* m_workError = nullptr;
    QLabel* m_lunchError = nullptr;
    QLabel* m_dinnerError = nullptr;
    bool m_loadingSettings = false;
    QTimeEdit* m_globalWorkStartEdit = nullptr;
    QTimeEdit* m_globalWorkEndEdit = nullptr;
    QTimeEdit* m_globalLunchStartEdit = nullptr;
    QTimeEdit* m_globalLunchEndEdit = nullptr;
    QTimeEdit* m_globalDinnerStartEdit = nullptr;
    QTimeEdit* m_globalDinnerEndEdit = nullptr;
    QCheckBox* m_mealSubsidyEnabledCheckBox = nullptr;
    QTimeEdit* m_globalMealSubsidyTimeEdit = nullptr;
    QCheckBox* m_overtimeOffsetsMissingWorkCheckBox = nullptr;
    QDoubleSpinBox* m_targetOvertimeHoursSpinBox = nullptr;
    int m_targetMinutesPerDay = 150;
    QTimer* m_globalSettingsSaveTimer = nullptr;
    AttendanceSettings::RecordRange m_visible;
    MonthlyReport m_monthlyReport;
    bool m_monthRefreshPending = false;
    bool m_statisticsRefreshPending = false;
};
