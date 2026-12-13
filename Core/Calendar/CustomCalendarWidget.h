#pragma once
#include <QCalendarWidget>
#include <QDate>
#include <QMap>
#include <QRect>
#include <QString>
#include <QTextCharFormat>

class QPainter;
class QTableView;

struct CalendarAttendanceData
{
    QString arrivalTime;
    QString departureTime;
    bool excludedFromTarget = false;
    QString details;
    QString badge;
    QString compactText;

    bool operator==(const CalendarAttendanceData&) const = default;
};

// 自定义日历控件，支持右键菜单
class CustomCalendarWidget final : public QCalendarWidget {
    Q_OBJECT

public:
    explicit CustomCalendarWidget(QWidget* parent = nullptr);

    void replaceAttendanceData(QMap<QDate, CalendarAttendanceData> attendanceData,
                               const QMap<QDate, QTextCharFormat>& dateFormats);
    void clearDateSelection();
    [[nodiscard]] QDate firstGridDate() const;

protected:
    void paintCell(QPainter* painter, const QRect& rect, QDate date) const override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

signals:
    void editRequested(const QDate& date);
    void deleteRequested(const QDate& date);

private:
    void showContextMenu(const QPoint& pos);
    [[nodiscard]] QDate dateFromPosition(const QPoint& pos) const;
    void updateThemeFormats();

    QMap<QDate, CalendarAttendanceData> m_attendanceData;
    QDate m_hoveredDate;
    QTableView* m_tableView = nullptr;
};
