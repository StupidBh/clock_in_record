#pragma once
#include "Attendance/AttendanceStatistics.h"
#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;

class MonthlyStatisticsPanel final : public QWidget {
    Q_OBJECT
public:
    explicit MonthlyStatisticsPanel(QWidget* parent = nullptr);
    void setReport(const MonthlyReport& report);
    void setOutlook(int issueDays, int missingDays, const MonthPlan& plan, bool reliable);
signals:
    void exportRequested();
    void editRequested(QDate date);
    void reviewRequested();
    void planningRequested();
    void chartsRequested();

private:
    void changeEvent(QEvent* event) override;
    void updateWarningLinks();
    QString m_warningMarkup;
    QLabel* m_period;
    QLabel* m_days;
    QLabel* m_actual;
    QLabel* m_total;
    QLabel* m_average;
    QLabel* m_missing;
    QLabel* m_meals;
    QLabel* m_target;
    QLabel* m_targetTotal;
    QLabel* m_percent;
    QLabel* m_unreadableCount;
    QLabel* m_pendingCount;
    QLabel* m_warning;
    QProgressBar* m_progress;
    QPushButton* m_details;
    QPushButton* m_review;
    QLabel* m_plan;
};
