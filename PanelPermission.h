#pragma once
#include <QObject>

class ApplicationsClient;
class LayerSurface;

class PanelPermission : public QObject
{
    Q_OBJECT

public:
    explicit PanelPermission(ApplicationsClient &applications, QObject *parent = nullptr);
    Q_INVOKABLE void check(const QString &appId, LayerSurface *panel, int scale);

private:
    ApplicationsClient &m_applications;
};
