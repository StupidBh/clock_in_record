#pragma once
#include "Attendance/AttendanceTypes.h"

class BatchAttendance;
class QWidget;

namespace BatchEditDialog {
    [[nodiscard]] bool importCalendar(QWidget* parent, const WorkSchedule& schedule, BatchAttendance& batch);
    [[nodiscard]] bool importAttendance(QWidget* parent, BatchAttendance& batch);
    [[nodiscard]] bool open(QWidget* parent,
                            QDate month,
                            const WorkSchedule& schedule,
                            BatchAttendance& batch,
                            const ShiftCycle& cycle = { });
}
