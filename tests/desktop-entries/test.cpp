#include "../../DesktopEntries.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

static int failures = 0;

static void check(bool okay, const char *what)
{
    std::printf("%s %s\n", okay ? "PASS" : "FAIL", what);
    if (!okay) ++failures;
}

static void write(const QString &directory, const QString &name, const QString &body)
{
    QDir().mkpath(directory);
    QFile file(directory + '/' + name);
    if (file.open(QIODevice::WriteOnly)) file.write(("[Desktop Entry]\nType=Application\n" + body).toUtf8());
}

static QString entry(const QString &name, const QString &id, const QString &extra = {})
{
    return "Name=" + name + "\nExec=/System/Services/openwave-launch " + id + "\n" + extra;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    const QString user = temporary.path() + "/user", system = temporary.path() + "/system";

    write(system, "plain.desktop", entry("Plain", "org.example.plain", "Icon=/icons/plain.svg\n"));
    write(system, "fields.desktop", "Name=Fields\nExec=/System/Services/openwave-launch org.example.fields %F\n");
    write(system, "shell.desktop", "Name=Shell\nExec=/bin/sh -c id\n");
    write(system, "chained.desktop", "Name=Chained\nExec=/System/Services/openwave-launch org.example.chained /etc/passwd\n");
    write(system, "badid.desktop", "Name=Bad\nExec=/System/Services/openwave-launch ../x\n");
    write(system, "noexec.desktop", "Name=NoExec\n");
    write(system, "hidden.desktop", entry("Hidden", "org.example.hidden", "Hidden=true\n"));
    write(system, "nodisplay.desktop", entry("NoDisplay", "org.example.nodisplay", "NoDisplay=true\n"));
    write(system, "onlyother.desktop", entry("Other", "org.example.other", "OnlyShowIn=GNOME;\n"));
    write(system, "onlyours.desktop", entry("Ours", "org.example.ours", "OnlyShowIn=GNOME;OpenWave;\n"));
    write(system, "notours.desktop", entry("Not", "org.example.not", "NotShowIn=OpenWave;\n"));
    write(system, "tryexec.desktop", entry("Try", "org.example.try", "TryExec=/nowhere/program\n"));
    write(system, "masked.desktop", entry("Masked", "org.example.masked"));
    write(user, "masked.desktop", entry("Masked", "org.example.masked", "NoDisplay=true\n"));
    write(system, "renamed.desktop", entry("System name", "org.example.renamed"));
    write(user, "renamed.desktop", entry("User name", "org.example.renamed"));
    write(user, "generated.desktop", entry("Generated", "waydroid.org.example.game"));
    write(system + "/vendor", "nested.desktop", entry("Nested", "org.example.nested"));

    const auto listed = oceanDesktopEntries({user, system});
    QHash<QString, OceanDesktopEntry> files;
    for (const auto &item : listed) files.insert(item.desktopId, item);

    check(files.value("plain.desktop").name == "Plain", "a system entry is listed with its name");
    check(files.value("plain.desktop").appId == "org.example.plain", "its app is the one openwave-launch names");
    check(files.value("plain.desktop").icon == "/icons/plain.svg", "its icon is read");
    check(files.value("plain.desktop").program == oceanLaunchProgram(), "it runs openwave-launch");
    check(files.value("fields.desktop").appId == "org.example.fields", "field codes are accepted");
    check(files.contains("shell.desktop") && files.value("shell.desktop").appId.isEmpty(),
          "another command is listed for appd to run, never run by Ocean");
    check(files.value("shell.desktop").program == oceanLaunchProgram(), "even then the program is openwave-launch");
    check(files.value("chained.desktop").appId.isEmpty() && files.value("badid.desktop").appId.isEmpty(),
          "a malformed openwave-launch line names no app");
    check(!files.contains("noexec.desktop"), "an entry without a command is not listed");
    check(files.value("onlyours.desktop").name == "Ours", "OnlyShowIn naming OpenWave is shown");
    check(!files.contains("hidden.desktop") && !files.contains("nodisplay.desktop"), "Hidden and NoDisplay are not shown");
    check(!files.contains("onlyother.desktop") && !files.contains("notours.desktop"), "OnlyShowIn and NotShowIn are honoured");
    check(!files.contains("tryexec.desktop"), "a failing TryExec is not shown");
    check(!files.contains("masked.desktop"), "a user entry can hide a system entry");
    check(files.value("renamed.desktop").name == "User name", "a user entry wins over a system entry");
    check(files.value("generated.desktop").appId == "waydroid.org.example.game", "a generated user entry is listed");
    check(files.contains("vendor-nested.desktop"), "subdirectories are scanned");
    QStringList names = files.keys();
    names.sort();
    check(listed.size() == names.size()
              && names == QStringList{"badid.desktop", "chained.desktop", "fields.desktop", "generated.desktop",
                                      "onlyours.desktop", "plain.desktop", "renamed.desktop", "shell.desktop",
                                      "vendor-nested.desktop"},
          "exactly these are listed, each once");
    return failures ? 1 : 0;
}
