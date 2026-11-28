#pragma once

#include <QString>

#include <functional>

class QLocalServer;
class QLockFile;

namespace AttendanceSingleInstance {
    [[nodiscard]] QString serverName();
    enum class StartupResult
    {
        Primary,
        Activated,
        Failed
    };
    [[nodiscard]] StartupResult start(QLockFile& lock, QLocalServer& server, const QString& name);
    [[nodiscard]] bool listen(QLocalServer& server, const QString& name);
    [[nodiscard]] bool notifyRunningInstance(const QString& name, int timeoutMilliseconds = 500);
    void acceptPendingConnections(QLocalServer& server, std::function<void()> activate);
} // namespace AttendanceSingleInstance
