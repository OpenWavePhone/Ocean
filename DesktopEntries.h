#pragma once
#include <QList>
#include <QString>
#include <QStringList>

struct OceanDesktopEntry
{
    QString desktopId;
    QString appId;
    QString name;
    QString icon;
    QString program;
};

QString oceanLaunchProgram();
QStringList oceanApplicationDirectories(const QString &home);
QList<OceanDesktopEntry> oceanDesktopEntries(const QStringList &directories,
    const QString &program = oceanLaunchProgram(), const QString &desktop = QStringLiteral("OpenWave"));
