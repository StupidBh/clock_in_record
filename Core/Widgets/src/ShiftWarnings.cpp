#include "Widgets/ShiftWarnings.h"
#include "Attendance/AttendanceFormatter.h"

#include <QAbstractButton>
#include <QMessageBox>

using namespace Qt::StringLiterals;

QString ShiftWarnings::summary(const QList<ShiftOverlap>& overlaps)
{
    if (overlaps.isEmpty()) {
        return { };
    }
    QStringList lines;
    for (const auto& overlap : overlaps) {
        const auto dates =
            u"%1 与 %2"_s.arg(overlap.date.addDays(-1).toString(Qt::ISODate), overlap.date.toString(Qt::ISODate));
        const auto start = overlap.start.toString(u"HH:mm"_s);
        const auto end = overlap.end.toString(u"HH:mm"_s);
        if (overlap.pending) {
            lines << u"%1 班次重叠：后一天 %2 已上班，前一班 %3 才结束。"_s.arg(dates, start, end);
        }
        else {
            const auto duration = AttendanceFormatter::formatMinutes(overlap.start.secsTo(overlap.end) / 60);
            lines << u"%1 班次重叠 %2（%3–%4）。"_s.arg(dates, duration, start, end);
        }
        if (lines.size() == 2 && overlaps.size() > 2) {
            lines << u"另有 %1 处重叠。"_s.arg(overlaps.size() - 2);
            break;
        }
    }
    lines << u"两个班次会分别统计，重叠时段可能重复计入工时。"_s;
    return lines.join(u'\n');
}

bool ShiftWarnings::confirm(QWidget* parent, const QList<ShiftOverlap>& overlaps)
{
    if (overlaps.isEmpty()) {
        return true;
    }
    QMessageBox box(QMessageBox::Warning,
                    u"班次重叠"_s,
                    summary(overlaps),
                    QMessageBox::Yes | QMessageBox::Cancel,
                    parent);
    box.button(QMessageBox::Yes)->setText(u"仍要保存"_s);
    box.button(QMessageBox::Cancel)->setText(u"取消"_s);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    return box.exec() == QMessageBox::Yes;
}
