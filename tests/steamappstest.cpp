#include "overlayplugin.h"
#include "steamapps.h"
#include "xattrcomment.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

namespace
{
// Küçük ikili shortcuts.vdf üretir: 1 giriş (appid + AppName) ve içinde
// gerçek dosyalardaki gibi bir "tags" node'u; stack mantığının tags'i
// giriş sanmaması gerektiğini sınar.
QByteArray makeShortcutsVdf(quint32 appId, const QString &appName)
{
    QByteArray data;
    auto cstr = [&data](const QByteArray &value) {
        data.append(value);
        data.append('\0');
    };
    auto byte = [&data](char value) { data.append(value); };

    byte(0x00);
    cstr("shortcuts");
    byte(0x00);
    cstr("0");
    byte(0x02);
    cstr("appid");
    const qint32 signedId = static_cast<qint32>(appId);
    data.append(reinterpret_cast<const char *>(&signedId), 4);
    byte(0x01);
    cstr("AppName");
    cstr(appName.toUtf8());
    byte(0x00);
    cstr("tags");
    byte(0x00);
    cstr("0");
    byte(0x01);
    cstr("0");
    cstr("favori");
    byte(0x08); // tags/0
    byte(0x08); // tags
    byte(0x08); // giriş 0
    byte(0x08); // shortcuts
    return data;
}

bool writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}
}

class SteamAppsTest : public QObject
{
    Q_OBJECT
private:
    QTemporaryDir m_tmp;
    QString m_root; // sahte Steam kökü
    QString m_library2; // ikinci kütüphane

    bool makeDir(const QString &path)
    {
        return QDir().mkpath(path);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_tmp.isValid());
        m_root = m_tmp.filePath(QStringLiteral("Steam"));
        m_library2 = m_tmp.filePath(QStringLiteral("library2"));

        // libraryfolders.vdf: kök + ikinci kütüphane
        const QString vdf = QStringLiteral(
                                "\"libraryfolders\"\n{\n"
                                "\t\"0\"\n\t{\n\t\t\"path\"\t\t\"%1\"\n\t}\n"
                                "\t\"1\"\n\t{\n\t\t\"label\"\t\t\"\"\n\t\t\"path\"\t\t\"%2\"\n\t}\n"
                                "}\n")
                                .arg(m_root, m_library2);
        QVERIFY(writeFile(m_root + QStringLiteral("/steamapps/libraryfolders.vdf"), vdf.toUtf8()));

        // Kurulu oyun manifestleri (her kütüphanede bir tane)
        QVERIFY(writeFile(m_root + QStringLiteral("/steamapps/appmanifest_227300.acf"),
                          "\"AppState\"\n{\n\t\"appid\"\t\t\"227300\"\n\t\"name\"\t\t\"Euro Truck Simulator 2\"\n}\n"));
        QVERIFY(writeFile(m_library2 + QStringLiteral("/steamapps/appmanifest_891040.acf"),
                          "\"AppState\"\n{\n\t\"appid\"\t\t\"891040\"\n\t\"name\"\t\t\"Pool 2D - Poolians\"\n}\n"));

        // Non-Steam kısayol: appid uint32 3665324850 -> compatdata klasör adı
        QVERIFY(writeFile(m_root + QStringLiteral("/userdata/123/config/shortcuts.vdf"),
                          makeShortcutsVdf(3665324850u, QStringLiteral("YandereSimulator.exe"))));

        // compatdata girdileri: bilinen iki + tamamen bilinmeyen bir AppID
        QVERIFY(makeDir(m_root + QStringLiteral("/steamapps/compatdata/227300")));
        QVERIFY(makeDir(m_root + QStringLiteral("/steamapps/compatdata/3665324850")));
        QVERIFY(makeDir(m_library2 + QStringLiteral("/steamapps/compatdata/4242424242")));

        qputenv("PROTONVIEW_STEAM_ROOTS", m_root.toUtf8());
    }

    void cleanupTestCase()
    {
        qunsetenv("PROTONVIEW_STEAM_ROOTS");
    }

    void steamRootsOverride()
    {
        const QStringList roots = SteamApps::steamRoots();
        QCOMPARE(roots.size(), 1);
        QVERIFY(roots.first().endsWith(QStringLiteral("/Steam")));
    }

    void libraryFolders()
    {
        const QStringList libraries = SteamApps::libraryFolders(m_root);
        QCOMPARE(libraries.size(), 2);
    }

    void applicationNames()
    {
        const QHash<QString, QString> names = SteamApps::applicationNames();
        QCOMPARE(names.value(QStringLiteral("227300")), QStringLiteral("Euro Truck Simulator 2"));
        QCOMPARE(names.value(QStringLiteral("891040")), QStringLiteral("Pool 2D - Poolians"));
        QCOMPARE(names.value(QStringLiteral("3665324850")), QStringLiteral("YandereSimulator.exe"));
        QVERIFY(!names.contains(QStringLiteral("4242424242")));
    }

    void compatdataEntries()
    {
        const QStringList entries = SteamApps::compatdataEntries();
        QCOMPARE(entries.size(), 3);
        QString appId;
        QVERIFY(SteamApps::compatdataAppId(entries.first(), &appId));
    }

    void compatdataAppIdPattern()
    {
        QString appId;
        QVERIFY(SteamApps::compatdataAppId(QStringLiteral("/x/steamapps/compatdata/1234567890"), &appId));
        QCOMPARE(appId, QStringLiteral("1234567890"));
        QVERIFY(SteamApps::compatdataAppId(QStringLiteral("/x/steamapps/compatdata/1234567890/")));
        QVERIFY(!SteamApps::compatdataAppId(QStringLiteral("/x/steamapps/compatdata/abc")));
        QVERIFY(!SteamApps::compatdataAppId(QStringLiteral("/x/steamapps/common/1234567890")));
        QVERIFY(!SteamApps::compatdataAppId(QStringLiteral("/x/compatdata/1234567890")));
        QVERIFY(!SteamApps::compatdataAppId(QStringLiteral("/home/user/Documents")));
        QVERIFY(!SteamApps::compatdataAppId(QStringLiteral("/x/steamapps/compatdata")));
    }

    void overlayPlugin()
    {
        ProtonViewOverlayPlugin plugin;
        const QString compatEntry = m_root + QStringLiteral("/steamapps/compatdata/227300");
        QCOMPARE(plugin.getOverlays(QUrl::fromLocalFile(compatEntry)), QStringList{QStringLiteral("protonview")});
        QVERIFY(plugin.getOverlays(QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("other.txt")))).isEmpty());
        QVERIFY(plugin.getOverlays(QUrl(QStringLiteral("https://example.org/x/steamapps/compatdata/227300"))).isEmpty());
    }

    void compatdataDisplayName()
    {
        const QHash<QString, QString> names{{QStringLiteral("227300"), QStringLiteral("Euro Truck Simulator 2")}};
        QCOMPARE(SteamApps::compatdataDisplayName(QStringLiteral("/x/steamapps/compatdata/227300"), names),
                 QStringLiteral("(Euro Truck Simulator 2) 227300"));
        QVERIFY(SteamApps::compatdataDisplayName(QStringLiteral("/x/steamapps/compatdata/4242424242"), names).isEmpty());
        QVERIFY(SteamApps::compatdataDisplayName(QStringLiteral("/home/user/Documents"), names).isEmpty());
    }

    void directoryComment()
    {
        const QString dir = m_root + QStringLiteral("/steamapps/compatdata/227300");
        QVERIFY(SteamApps::directoryComment(dir).isEmpty());
        QVERIFY(SteamApps::writeDirectoryComment(dir, QStringLiteral("Euro Truck Simulator 2")));
        QCOMPARE(SteamApps::directoryComment(dir), QStringLiteral("Euro Truck Simulator 2"));
        QVERIFY(QFile::remove(dir + QStringLiteral("/.directory")));
        QVERIFY(SteamApps::directoryComment(dir).isEmpty());
    }

    void xattrComment()
    {
        const QString dir = m_tmp.filePath(QStringLiteral("xattrtest"));
        QVERIFY(makeDir(dir));
        if (!XattrComment::set(dir, QStringLiteral("Test Oyunu"))) {
            QSKIP("Dosya sistemi user.* xattr desteklemiyor");
        }
        QCOMPARE(XattrComment::get(dir), QStringLiteral("Test Oyunu"));
        QVERIFY(XattrComment::remove(dir));
        QVERIFY(XattrComment::get(dir).isEmpty());
    }
};

QTEST_MAIN(SteamAppsTest)
#include "steamappstest.moc"
