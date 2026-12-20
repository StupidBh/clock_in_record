#pragma once
#include "Attendance/AttendanceTypes.h"
#include <QJsonObject>
#include <QMap>
#include <optional>

#include <array>

struct MonthlyReport;

struct PayEstimate
{
    std::array<int, 3> minutes { };
    std::array<qint64, 3> cents { };
    qint64 meals = 0;

    [[nodiscard]] qint64 total() const { return cents[0] + cents[1] + cents[2] + meals; }
};

struct PayRates
{
    bool enabled = false;
    int hourlyCents = 0;
    int mealCents = 0;
    std::array<int, 3> percentages { 150, 200, 300 };
    bool operator==(const PayRates&) const = default;
    [[nodiscard]] PayEstimate estimate(const MonthlyReport& report) const;
};

struct TimeOffEntry
{
    QDate date;
    int minutes;
    QString reason;
    bool operator==(const TimeOffEntry&) const = default;
};

struct PersonalPlan
{
    QMap<QString, WorkSchedule> templates;
    QList<TimeOffEntry> ledger;
    ShiftCycle cycle;
    PayRates pay;
    QMap<int, int> allowances;
    QList<TimeOffEntry> annualLeave;
    bool operator==(const PersonalPlan&) const = default;

    [[nodiscard]] int usedLeave(int year) const;
    [[nodiscard]] bool hasPolicy() const;
    [[nodiscard]] bool valid() const;
    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static std::optional<PersonalPlan> fromJson(const QJsonObject& object);
};
