#pragma once
#include <QDate>
class QWidget;

namespace WorkPolicyDialog {
    [[nodiscard]] bool open(QWidget* parent, QDate month);
}
