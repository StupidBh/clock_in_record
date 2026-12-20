#pragma once
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>

#include <iostream>

namespace TestSupport {
    inline int failures = 0;

    inline void expect(const bool condition, const char* name)
    {
        if (!condition) {
            std::cerr << name << '\n';
            ++failures;
        }
    }

    inline void expectTrue(const char* name, const bool value)
    {
        expect(value, name);
    }

    inline void expectFalse(const char* name, const bool value)
    {
        expect(!value, name);
    }

    inline void expectEqual(const char* name, const int actual, const int expected)
    {
        if (actual != expected) {
            std::cerr << name << ": expected " << expected << ", got " << actual << '\n';
            ++failures;
        }
    }

    inline void expectEqual(const char* name, const QString& actual, const QString& expected)
    {
        if (actual != expected) {
            std::cerr << name << ": expected \"" << expected.toStdString() << "\", got \"" << actual.toStdString()
                      << "\"\n";
            ++failures;
        }
    }

    [[nodiscard]] inline bool isolateSettings(const QTemporaryDir& directory, const QString& name)
    {
        if (!directory.isValid()) {
            std::cerr << "failed to create temporary settings directory\n";
            return false;
        }
        QCoreApplication::setOrganizationName(QStringLiteral("AttendanceAppTests"));
        QCoreApplication::setApplicationName(name);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.path());
        return true;
    }
} // namespace TestSupport
