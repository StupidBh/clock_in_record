#pragma once
#include "Attendance/AttendanceTypes.h"
#include <QJsonObject>
#include <QMap>
#include <optional>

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
    bool operator==(const PersonalPlan&) const = default;

    [[nodiscard]] bool valid() const;
    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static std::optional<PersonalPlan> fromJson(const QJsonObject& object);
};
