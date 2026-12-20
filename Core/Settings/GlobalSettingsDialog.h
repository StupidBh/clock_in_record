#pragma once
#include "Settings/AttendanceSettings.h"

#include <QDialog>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QTimeEdit;
class QTimer;

class GlobalSettingsDialog final : public QDialog {
    Q_OBJECT

public:
    explicit GlobalSettingsDialog(QWidget* parent = nullptr);
    ~GlobalSettingsDialog() override;

    [[nodiscard]] const AttendanceSettings::GlobalSettings& settings() const;
    [[nodiscard]] QString storageError() const;
    void reload();

signals:
    void settingsChanged();
    void storageErrorChanged(const QString& message);

private:
    struct TimeRange
    {
        QTimeEdit* start;
        QTimeEdit* end;
        QLabel* error;
    };

    void setupUi();
    void load();
    void recover();
    void onEdited();
    [[nodiscard]] bool validate(const WorkSchedule& schedule);
    void showStatus(const QString& status, const QString& error = { });
    void save();
    void finishEditing();

    AttendanceSettings::GlobalSettings m_settings;
    TimeRange m_work { };
    TimeRange m_lunch { };
    TimeRange m_dinner { };
    QTimeEdit* m_mealTime = nullptr;
    QCheckBox* m_mealEnabled = nullptr;
    QCheckBox* m_offsetEnabled = nullptr;
    QDoubleSpinBox* m_targetHours = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_error = nullptr;
    QPushButton* m_repair = nullptr;
    QTimer* m_saveTimer = nullptr;
    QString m_storageError;
    bool m_loading = false;
    bool m_invalid = false;
};
