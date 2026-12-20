#include "Settings/PersonalPlan.h"
#include "Attendance/WorkTimeCalculator.h"
#include <QJsonArray>

using namespace Qt::StringLiterals;

bool PersonalPlan::valid() const
{
    if (templates.size() > 64 || ledger.size() > 4096) {
        return false;
    }
    for (const auto& [name, schedule] : templates.asKeyValueRange()) {
        if (name.trimmed().isEmpty() || name != name.trimmed() || name.size() > 40 ||
            !WorkTimeCalculator::hasValidSchedule(schedule)) {
            return false;
        }
    }
    QDate previous;
    for (const auto& [date, minutes, reason] : ledger) {
        if (date.toString(Qt::ISODate).isEmpty() || date < previous || minutes == 0 || minutes < -14400 ||
            minutes > 14400 || reason.size() > 120 || reason.trimmed().isEmpty()) {
            return false;
        }
        previous = date;
    }
    return true;
}

QJsonObject PersonalPlan::toJson() const
{
    QJsonObject schedules;
    for (const auto& [name, schedule] : templates.asKeyValueRange()) {
        const auto& [start, end, lunch, lunchEnd, dinner, dinnerEnd, meal] = schedule;
        QJsonArray values;
        for (const auto time : { start, end, lunch, lunchEnd, dinner, dinnerEnd, meal }) {
            values.append(time.toString(u"HH:mm"_s));
        }
        schedules.insert(name, values);
    }
    QJsonArray entries;
    for (const auto& [date, minutes, reason] : ledger) {
        entries.append(QJsonArray { date.toString(Qt::ISODate), minutes, reason });
    }
    return { { u"templates"_s, schedules }, { u"ledger"_s, entries } };
}

std::optional<PersonalPlan> PersonalPlan::fromJson(const QJsonObject& object)
{
    PersonalPlan plan;
    const auto schedules = object[u"templates"_s].toObject();
    for (const auto& [name, value] : schedules.asKeyValueRange()) {
        const auto values = value.toArray();
        const auto time = [&](int i) {
            return QTime::fromString(values.at(i).toString(), u"HH:mm"_s);
        };
        const WorkSchedule schedule { time(0), time(1), time(2), time(3), time(4), time(5), time(6) };
        plan.templates.insert(name.toString(), schedule);
    }
    for (const auto& row : object[u"ledger"_s].toArray()) {
        const auto fields = row.toArray();
        plan.ledger.append(
            { QDate::fromString(fields.at(0).toString(), Qt::ISODate), fields.at(1).toInt(), fields.at(2).toString() });
    }
    if (!plan.valid() || plan.toJson() != object) {
        return std::nullopt;
    }
    return plan;
}
