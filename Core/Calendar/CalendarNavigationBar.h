#pragma once
#include <QWidget>

class QCalendarWidget;
class QPushButton;

class CalendarNavigationBar final : public QWidget {
    Q_OBJECT
public:
    explicit CalendarNavigationBar(QCalendarWidget& calendar, QWidget* parent = nullptr);
    [[nodiscard]] bool showsHours() const;

signals:
    void viewChanged();

private:
    QPushButton* m_hours;
};
