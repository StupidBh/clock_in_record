#pragma once
#include "Settings/AttendanceSettings.h"
#include "Attendance/AttendanceStatistics.h"

#include <QDate>
#include <QDialog>

#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTimeEdit;
class QVBoxLayout;

// 时间设置对话框
class TimeSettingDialog final : public QDialog {
    Q_OBJECT

public:
    explicit TimeSettingDialog(const QDate& date, QWidget* parent = nullptr);
    TimeSettingDialog(const QDate& date, const AttendanceSettings::GlobalSettings& globalSettings, QWidget* parent);
    [[nodiscard]] AttendanceRecord record() const;

private slots:
    void calculateWorkTime() const;
    void editDetails();
    void deleteAndClose();
    void saveAndClose();

private:
    void setupUi();
    void loadRecord(QVBoxLayout& resultLayout);

    QDate m_date;
    ShiftCycle m_cycle;
    DayType m_automaticType = DayType::Automatic;
    DayDetails m_details;
    QPushButton* m_detailsButton = nullptr;
    QComboBox* m_dayType = nullptr;
    QComboBox* m_state = nullptr;
    QCheckBox* m_nextDay = nullptr;
    QLabel* m_forecast = nullptr;
    MonthlyRules m_rules;
    MonthlyStatistics m_otherDays;
    bool m_incompleteMonth = false;
    std::optional<AttendanceRecord> m_original;
    std::optional<AttendanceRecord> m_beforeLeave;
    QCheckBox* m_needAverageCalCheckBox = nullptr;
    QCheckBox* m_allWorkIsOvertimeCheckBox = nullptr;
    QTimeEdit* m_arrivalTimeEdit = nullptr;
    QTimeEdit* m_departureTimeEdit = nullptr;
    QLabel* m_resultLabel = nullptr;
    QLabel* m_resultDetailLabel = nullptr;
    QLabel* m_actualWorkValueLabel = nullptr;
    QLabel* m_standardWorkValueLabel = nullptr;
    QLabel* m_breakValueLabel = nullptr;
    QLabel* m_overtimeValueLabel = nullptr;
    QPushButton* m_deleteButton = nullptr;
    QPushButton* m_saveButton = nullptr;
    WorkSchedule m_schedule;
    QMap<QString, WorkSchedule> m_templates;
};
