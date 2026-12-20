#include "Settings/PersonalPlan.h"
#include "Attendance/AttendanceStatistics.h"
#include "Attendance/WorkTimeCalculator.h"
#include <QJsonArray>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
    QJsonArray encodeSchedule(const WorkSchedule& schedule)
    {
        const auto& [start, end, lunch, lunchEnd, dinner, dinnerEnd, meal] = schedule;
        QJsonArray values;
        for (const auto t : { start, end, lunch, lunchEnd, dinner, dinnerEnd, meal }) {
            values.append(t.toString(u"HH:mm"_s));
        }
        return values;
    }

    WorkSchedule decodeSchedule(const QJsonArray& values)
    {
        const auto time = [&](const int i) {
            return QTime::fromString(values.at(i).toString(), u"HH:mm"_s);
        };
        return { .workStartTime = time(0),
                 .workEndTime = time(1),
                 .lunchBreakStart = time(2),
                 .lunchBreakEnd = time(3),
                 .dinnerBreakStart = time(4),
                 .dinnerBreakEnd = time(5),
                 .mealSubsidyTime = time(6) };
    }

    bool validEntries(const QList<TimeOffEntry>& rows, const bool annual)
    {
        if (rows.size() > 4096) {
            return false;
        }
        QDate previous;
        for (const auto& [date, minutes, reason] : rows) {
            if (date.toString(Qt::ISODate).isEmpty() || date < previous || minutes == 0 ||
                minutes < (annual ? 1 : -14400) || minutes > 14400 || reason.size() > 120 ||
                reason.trimmed().isEmpty()) {
                return false;
            }
            previous = date;
        }
        return true;
    }

    QJsonArray encodeEntries(const QList<TimeOffEntry>& rows)
    {
        QJsonArray entries;
        for (const auto& [date, minutes, reason] : rows) {
            entries.append(QJsonArray { date.toString(Qt::ISODate), minutes, reason });
        }
        return entries;
    }

    QList<TimeOffEntry> decodeEntries(const QJsonArray& entries)
    {
        QList<TimeOffEntry> result;
        for (const auto& row : entries) {
            const auto fields = row.toArray();
            result.append({ QDate::fromString(fields.at(0).toString(), Qt::ISODate),
                            fields.at(1).toInt(),
                            fields.at(2).toString() });
        }
        return result;
    }
} // namespace

PayEstimate PayRates::estimate(const MonthlyReport& report) const
{
    PayEstimate result;
    if (!enabled) {
        return result;
    }
    for (const auto& [date, day] : report.days.asKeyValueRange()) {
        if (!day || day->record.state != RecordState::Complete) {
            continue;
        }
        const auto type = day->record.dayType;
        const int band = type == DayType::Holiday ? 2 : isWorkday(date, type) ? 0 : 1;
        result.minutes[band] += day->rawWork.overtimeMinutes;
        if (day->countsMeal) {
            result.meals += mealCents;
        }
    }
    for (int i = 0; i < 3; ++i) {
        // Accumulate first, round half up to cents once per pay band.
        result.cents[i] = (qint64(result.minutes[i]) * hourlyCents * percentages[i] + 3000) / 6000;
    }
    return result;
}

int PersonalPlan::usedLeave(const int year) const
{
    int total = 0;
    for (const auto& entry : annualLeave) {
        if (entry.date.year() == year) {
            total += entry.minutes;
        }
    }
    return total;
}

bool PersonalPlan::hasPolicy() const
{
    return cycle != ShiftCycle { } || pay != PayRates { } || !allowances.isEmpty() || !annualLeave.isEmpty();
}

bool PersonalPlan::valid() const
{
    if (templates.size() > 64 || !validEntries(ledger, false) || !validEntries(annualLeave, true)) {
        return false;
    }
    for (const auto& [name, schedule] : templates.asKeyValueRange()) {
        if (name.trimmed().isEmpty() || name != name.trimmed() || name.size() > 40 ||
            !WorkTimeCalculator::hasValidSchedule(schedule)) {
            return false;
        }
    }
    if (cycle != ShiftCycle { }) {
        if (cycle.days.isEmpty() || cycle.days.size() > 56 || cycle.first.toString(Qt::ISODate).isEmpty() ||
            cycle.last.toString(Qt::ISODate).isEmpty() || cycle.first > cycle.last) {
            return false;
        }
        for (const auto& entry : cycle.days) {
            if (entry && !WorkTimeCalculator::hasValidSchedule(*entry)) {
                return false;
            }
        }
    }
    if (pay.hourlyCents < 0 || pay.hourlyCents > 10'000'000 || (pay.enabled && !pay.hourlyCents) || pay.mealCents < 0 ||
        pay.mealCents > 1'000'000) {
        return false;
    }
    for (int rate : pay.percentages) {
        if (rate < 0 || rate > 1000) {
            return false;
        }
    }
    for (const auto& [year, quota] : allowances.asKeyValueRange()) {
        if (year < 1 || year > 9999 || quota <= 0 || quota > 366 * 1440) {
            return false;
        }
    }
    return true;
}

QJsonObject PersonalPlan::toJson() const
{
    QJsonObject schedules;
    for (const auto& [name, schedule] : templates.asKeyValueRange()) {
        schedules.insert(name, encodeSchedule(schedule));
    }
    QJsonObject result { { u"templates"_s, schedules }, { u"ledger"_s, encodeEntries(ledger) } };
    if (hasPolicy()) {
        QJsonArray days;
        for (const auto& day : cycle.days) {
            days.append(day ? QJsonValue(encodeSchedule(*day)) : QJsonValue(QJsonValue::Null));
        }
        QJsonObject quotas;
        for (const auto& [year, quota] : allowances.asKeyValueRange()) {
            quotas.insert(QString::number(year), quota);
        }
        result.insert(u"profileVersion"_s, 1);
        result.insert(u"cycle"_s,
                      QJsonObject { { u"first"_s, cycle.first.toString(Qt::ISODate) },
                                    { u"last"_s, cycle.last.toString(Qt::ISODate) },
                                    { u"days"_s, days } });
        result.insert(u"pay"_s,
                      QJsonArray { pay.enabled,
                                   pay.hourlyCents,
                                   pay.mealCents,
                                   pay.percentages[0],
                                   pay.percentages[1],
                                   pay.percentages[2] });
        result.insert(u"allowances"_s, quotas);
        result.insert(u"annualLeave"_s, encodeEntries(annualLeave));
    }
    return result;
}

std::optional<PersonalPlan> PersonalPlan::fromJson(const QJsonObject& object)
{
    PersonalPlan plan;
    const auto schedules = object[u"templates"_s].toObject();
    for (const auto& [name, value] : schedules.asKeyValueRange()) {
        plan.templates.insert(name.toString(), decodeSchedule(value.toArray()));
    }
    plan.ledger = decodeEntries(object[u"ledger"_s].toArray());
    if (object.contains(u"profileVersion"_s)) {
        const auto cycle = object[u"cycle"_s].toObject();
        plan.cycle.first = QDate::fromString(cycle[u"first"_s].toString(), Qt::ISODate);
        plan.cycle.last = QDate::fromString(cycle[u"last"_s].toString(), Qt::ISODate);
        for (const auto& day : cycle[u"days"_s].toArray()) {
            plan.cycle.days.append(day.isNull() ? std::nullopt : std::optional(decodeSchedule(day.toArray())));
        }
        const auto pay = object[u"pay"_s].toArray();
        if (pay.size() != 6) {
            return std::nullopt;
        }
        plan.pay = { .enabled = pay.at(0).toBool(),
                     .hourlyCents = pay.at(1).toInt(),
                     .mealCents = pay.at(2).toInt(),
                     .percentages = { pay.at(3).toInt(), pay.at(4).toInt(), pay.at(5).toInt() } };
        const auto quotas = object[u"allowances"_s].toObject();
        for (const auto& [year, quota] : quotas.asKeyValueRange()) {
            plan.allowances.insert(year.toString().toInt(), quota.toInt());
        }
        plan.annualLeave = decodeEntries(object[u"annualLeave"_s].toArray());
    }
    if (!plan.valid() || plan.toJson() != object) {
        return std::nullopt;
    }
    return plan;
}
