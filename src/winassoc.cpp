#include "winassoc.h"

#ifdef Q_OS_WIN
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <shlobj.h>

void registerFileType() {
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString command = QStringLiteral("\"%1\" \"%2\"").arg(exe, QStringLiteral("%1"));
    QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
    if (classes.value(QStringLiteral(".omasheet/Default")).toString() == QStringLiteral("Omasheet.Character")
        && classes.value(QStringLiteral("Omasheet.Character/shell/open/command/Default")).toString() == command)
        return;
    classes.setValue(QStringLiteral(".omasheet/Default"), QStringLiteral("Omasheet.Character"));
    classes.setValue(QStringLiteral("Omasheet.Character/Default"),
                     QCoreApplication::translate("WinAssoc", "Omasheet character"));
    classes.setValue(QStringLiteral("Omasheet.Character/DefaultIcon/Default"), QStringLiteral("\"%1\",0").arg(exe));
    classes.setValue(QStringLiteral("Omasheet.Character/shell/open/command/Default"), command);
    classes.sync();
    // Explorer picks up the new file type at once.
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}
#else
void registerFileType() {}
#endif
