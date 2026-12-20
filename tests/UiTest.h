#pragma once
#include "Application/Theme.h"
#include "TestSupport.h"
#include <QAbstractButton>
#include <QApplication>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <initializer_list>

using namespace Qt::StringLiterals;

namespace UiTest {
    using TestSupport::expectFalse;
    using TestSupport::expectTrue;

    [[nodiscard]] inline bool clickWithoutUnexpectedMessageBox(QAbstractButton& button)
    {
        bool messageBoxShown = false;
        QTimer messageBoxGuard;
        messageBoxGuard.setSingleShot(true);
        QObject::connect(&messageBoxGuard, &QTimer::timeout, &button, [&messageBoxShown]() {
            for (QWidget* const widget : QApplication::topLevelWidgets()) {
                if (auto* const messageBox = qobject_cast<QMessageBox*>(widget)) {
                    messageBoxShown = true;
                    messageBox->reject();
                }
            }
        });

        messageBoxGuard.start(100);
        button.click();
        messageBoxGuard.stop();
        return !messageBoxShown;
    }

    [[nodiscard]] inline int
        run(int argc, char* argv[], const QString& name, const std::initializer_list<void (*)()> tests)
    {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication application(argc, argv);
        application.setStyle(u"Fusion"_s);
        application.setFont(QFont(u"Microsoft YaHei"_s, 9));
        AttendanceTheme::apply(application, Qt::ColorScheme::Light);
        for (const auto test : tests) {
            QTemporaryDir settingsDirectory;
            if (!TestSupport::isolateSettings(settingsDirectory, name)) {
                return 1;
            }
            test();
        }
        return TestSupport::failures == 0 ? 0 : 1;
    }
} // namespace UiTest
