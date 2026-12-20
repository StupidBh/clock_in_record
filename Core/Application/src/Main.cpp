#include "Application/AttendanceMainWindow.h"
#include "Application/SingleInstance.h"
#include "Application/Theme.h"
#include "Settings/AttendanceSettings.h"

#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QLocalServer>
#include <QLockFile>
#include <QDir>
#include <QMessageBox>
#include <QStyleFactory>
#include <QStyleHints>

using namespace Qt::StringLiterals;

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    app.setStyle(QStyleFactory::create(u"Fusion"_s));

    app.setWindowIcon(QIcon(u":/Icons/logo.ico"_s));
    app.setApplicationName(u"AttendanceApp"_s);
    app.setOrganizationName(u"MyCompany"_s);

    QFont font = app.font();
    font.setFamily(u"Microsoft YaHei"_s);
    font.setPointSize(9);
    app.setFont(font);

    AttendanceTheme::apply(app, app.styleHints()->colorScheme());
    QObject::connect(app.styleHints(),
                     &QStyleHints::colorSchemeChanged,
                     &app,
                     [&app](const Qt::ColorScheme colorScheme) { AttendanceTheme::apply(app, colorScheme); });

    const QString serverName = AttendanceSingleInstance::serverName();
    QLockFile lock(QDir::temp().filePath(serverName + u".lock"));
    QLocalServer localServer;
    const auto startup = AttendanceSingleInstance::start(lock, localServer, serverName);
    if (startup == AttendanceSingleInstance::StartupResult::Activated) {
        return 0;
    }
    if (startup == AttendanceSingleInstance::StartupResult::Failed) {
        QMessageBox::warning(nullptr, u"启动失败"_s, u"无法取得实例锁或激活已有窗口，请稍后重试。"_s);
        return 1;
    }

    if (AttendanceSettings::hasNewerStorageVersion(QSettings { })) {
        QMessageBox::warning(nullptr,
                             u"需要更新应用"_s,
                             u"本机考勤数据由更高版本保存，请使用新版 AttendanceApp 打开。"_s);
        return 1;
    }

    AttendanceMainWindow window;

    QObject::connect(&localServer, &QLocalServer::newConnection, &window, [&window, &localServer]() {
        AttendanceSingleInstance::acceptPendingConnections(localServer, [&window]() { window.raiseAndActivate(); });
    });

    window.show();

    return app.exec();
}
