#pragma once
#include "Attendance/AttendanceTypes.h"

#include <QByteArray>
#include <QDate>
#include <QMap>
#include <QSet>

namespace MonthlyCsv {
    [[nodiscard]] QByteArray render(const QDate& month,
                                    const QMap<QDate, AttendanceRecord>& visibleRecords,
                                    const QSet<QDate>& corruptDates,
                                    bool mealEnabled,
                                    bool offsetEnabled,
                                    int targetMinutesPerDay);
}
