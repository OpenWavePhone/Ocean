#include "PermissionClient.h"
#include <QTimer>

namespace OpenWave {

struct PermissionClient::Transport {};

PermissionClient::PermissionClient(QObject *parent) : QAbstractListModel(parent) {}
PermissionClient::~PermissionClient() = default;
int PermissionClient::rowCount(const QModelIndex &) const { return 0; }
QVariant PermissionClient::data(const QModelIndex &, int) const { return {}; }
QHash<int, QByteArray> PermissionClient::roleNames() const { return {}; }
void PermissionClient::requestPermission(const QString &) {}
void PermissionClient::checkPermission(const QString &) {}
void PermissionClient::getPermissionStatus(const QString &) {}
void PermissionClient::listPermissions() {}
void PermissionClient::subscribePermissionChanges() {}
void PermissionClient::refreshApplications() {}
void PermissionClient::revokePermission(const QString &, const QString &) {}
void PermissionClient::setPermission(const QString &, const QString &, const QString &, const QString &) {}
void PermissionClient::call(const QString &, const QStringList &, Completion) {}
void PermissionClient::checkPermissionAsync(const QString &, PermissionCompletion) {}
void PermissionClient::requestPermissionAsync(const QString &permission, PermissionCompletion completion)
{
    const bool allowed = permission == QLatin1String("overlay.display")
        && !qEnvironmentVariableIsSet("FAKE_PERMISSION_DENIED");
    QTimer::singleShot(20, this, [allowed, completion] { completion(allowed ? Granted : Denied, {}); });
}

}
