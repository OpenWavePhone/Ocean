#include "DesktopEntries.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#pragma push_macro("signals")
#undef signals
#include <gio/gio.h>
#pragma pop_macro("signals")

#ifndef OCEAN_LAUNCH_PROGRAM
#define OCEAN_LAUNCH_PROGRAM "/System/Services/openwave-launch"
#endif

namespace {
constexpr qint64 EntryLimit = 65536;
constexpr const char *Group = "Desktop Entry";

QString text(GKeyFile *file, const char *key)
{
    char *value = g_key_file_get_string(file, Group, key, nullptr);
    const QString result = value ? QString::fromUtf8(value) : QString();
    g_free(value);
    return result;
}

QStringList list(GKeyFile *file, const char *key)
{
    return text(file, key).split(QLatin1Char(';'), Qt::SkipEmptyParts);
}

bool shown(GKeyFile *file, const QString &desktop)
{
    if (text(file, "Type") != QStringLiteral("Application")
        || g_key_file_get_boolean(file, Group, "Hidden", nullptr)
        || g_key_file_get_boolean(file, Group, "NoDisplay", nullptr))
        return false;
    if (g_key_file_has_key(file, Group, "OnlyShowIn", nullptr) && !list(file, "OnlyShowIn").contains(desktop))
        return false;
    if (list(file, "NotShowIn").contains(desktop))
        return false;
    const QString attempt = text(file, "TryExec");
    if (attempt.isEmpty()) return true;
    if (QDir::isAbsolutePath(attempt)) return QFileInfo(attempt).isExecutable();
    return !QStandardPaths::findExecutable(attempt).isEmpty();
}

QString launchedApplication(const QString &exec, const QString &program)
{
    static const QRegularExpression identifier(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9._-]{0,127}\\z"));
    static const QStringList fieldCodes{"%f", "%F", "%u", "%U", "%i", "%c", "%k"};
    int count = 0;
    char **arguments = nullptr;
    if (!g_shell_parse_argv(exec.toUtf8().constData(), &count, &arguments, nullptr))
        return {};
    QString id;
    if (count >= 2 && QString::fromUtf8(arguments[0]) == program) {
        id = QString::fromUtf8(arguments[1]);
        for (int i = 2; i < count; ++i)
            if (!fieldCodes.contains(QString::fromUtf8(arguments[i]))) id.clear();
        if (!identifier.match(id).hasMatch()) id.clear();
    }
    g_strfreev(arguments);
    return id;
}
}

QString oceanLaunchProgram()
{
    return QStringLiteral(OCEAN_LAUNCH_PROGRAM);
}

QStringList oceanApplicationDirectories(const QString &home)
{
    return {home + QStringLiteral("/.local/share/applications"), QStringLiteral("/usr/share/applications")};
}

QList<OceanDesktopEntry> oceanDesktopEntries(const QStringList &directories,
    const QString &program, const QString &desktop)
{
    QList<OceanDesktopEntry> entries;
    QSet<QString> seen;
    for (const QString &directory : directories) {
        const QDir base(directory);
        QStringList paths;
        QDirIterator iterator(directory, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (iterator.hasNext()) paths.append(iterator.next());
        paths.sort();
        for (const QString &path : std::as_const(paths)) {
            const QString desktopId = base.relativeFilePath(path).replace(QLatin1Char('/'), QLatin1Char('-'));
            if (seen.contains(desktopId)) continue;
            seen.insert(desktopId);
            if (QFileInfo(path).size() > EntryLimit) continue;
            GKeyFile *file = g_key_file_new();
            if (g_key_file_load_from_file(file, QFile::encodeName(path).constData(), G_KEY_FILE_NONE, nullptr)
                && shown(file, desktop)) {
                char *name = g_key_file_get_locale_string(file, Group, "Name", nullptr, nullptr);
                if (name && *name && !text(file, "Exec").isEmpty())
                    entries.append({desktopId, launchedApplication(text(file, "Exec"), program),
                                    QString::fromUtf8(name), text(file, "Icon"), program});
                g_free(name);
            }
            g_key_file_free(file);
        }
    }
    return entries;
}
