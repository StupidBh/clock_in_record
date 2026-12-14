#pragma once
#include "Application/Theme.h"
#include <QAbstractButton>
#include <QApplication>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <initializer_list>

using namespace Qt::StringLiterals;

namespace UiTest {
    inline int failures = 0;

    inline bool clickWithoutUnexpectedMessageBox(QAbstractButton& button)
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

    inline void expectTrue(const char* name, const bool value)
    {
        if (value) {
            return;
        }

        std::cerr << name << ": expected true\n";
        failures++;
    }

    inline void expectFalse(const char* name, const bool value)
    {
        expectTrue(name, !value);
    }

    inline int run(int argc, char* argv[], const QString& name, std::initializer_list<void (*)()> tests)
    {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication application(argc, argv);
        application.setStyle(u"Fusion"_s);
        application.setFont(QFont(u"Microsoft YaHei"_s, 9));
        AttendanceTheme::apply(application, Qt::ColorScheme::Light);
        QTemporaryDir settingsDirectory;
        if (!settingsDirectory.isValid()) {
            std::cerr << "failed to create temporary settings directory\n";
            return 1;
        }

        QCoreApplication::setOrganizationName(u"AttendanceAppTests"_s);
        QCoreApplication::setApplicationName(name);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());

        for (auto test : tests) {
            test();
        }
        return failures == 0 ? 0 : 1;
    }
} // namespace UiTest
