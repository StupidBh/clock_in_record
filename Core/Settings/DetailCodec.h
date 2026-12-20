#pragma once
#include "Attendance/AttendanceTypes.h"

#include <QJsonObject>
#include <optional>

namespace DetailCodec {
    [[nodiscard]] QJsonObject encode(const DayDetails& details);
    [[nodiscard]] std::optional<DayDetails> decode(const QJsonObject& object);
}
