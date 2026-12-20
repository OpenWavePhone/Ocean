#include "PanelPermission.h"
#include "LayerShellServer.h"
#include <OpenWave/ApplicationsClient.h>
#include <QDebug>
#include <QPointer>

PanelPermission::PanelPermission(ApplicationsClient &applications, QObject *parent)
    : QObject(parent)
    , m_applications(applications)
{
}

void PanelPermission::check(const QString &appId, LayerSurface *panel, int scale)
{
    if (!panel)
        return;
    m_applications.queryPermission(appId, QStringLiteral("overlay.display"),
        [appId, scale, target = QPointer<LayerSurface>(panel)](const QVariantList &values, const QString &error) {
            if (!error.isEmpty())
                qWarning().noquote() << "Panel permission check failed:" << error;
            if (!target)
                return;
            if (error.isEmpty() && values.value(0).toString() == QLatin1String("granted"))
                target->admit(appId, scale);
            else
                target->refuse();
        });
}
