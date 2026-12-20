#pragma once
#include "Attendance/AttendanceTypes.h"

class BatchAttendance;
class QWidget;

namespace BatchEditDialog {
    bool importCalendar(QWidget* parent, const WorkSchedule& schedule, BatchAttendance& batch);
    bool importAttendance(QWidget* parent, BatchAttendance& batch);
    bool open(QWidget* parent,
              QDate month,
              const WorkSchedule& schedule,
              BatchAttendance& batch,
              const ShiftCycle& cycle = { });
}
