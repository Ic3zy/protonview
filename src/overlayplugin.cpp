#include "overlayplugin.h"

#include "steamapps.h"
#include "xattrcomment.h"

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

namespace
{
// Dolphin'de her görünüm için ayrı RolesUpdater (dolayısıyla ayrı plugin
// örneği) yaratılır. Tüm örnekler bu process-geneli durumu paylaşır:
// isim cache'i, arka plan yüklemesi ve xattr senkronu bir kez yapılır.
class SharedState : public QObject
{
    Q_OBJECT
public:
    static SharedState *instance()
    {
        static SharedState state;
        return &state;
    }

    // getOverlays ana thread'den çağrılır; burada yalnızca ucuz kontroller var.
    void ensureLoaded()
    {
        if (m_loading) {
            return;
        }
        if (m_loaded && m_loadedAt.secsTo(QDateTime::currentDateTime()) < 180) {
            return; // TTL tazeliğinde cache yeterli
        }
        startLoad();
    }

    void queueCommentSync(const QString &path, const QString &appId)
    {
        if (!m_loaded || m_noXattr || m_syncedPaths.contains(path)) {
            return;
        }
        const QString name = m_names.value(appId);
        if (name.isEmpty()) {
            return;
        }
        m_syncedPaths.insert(path);
        QThreadPool::globalInstance()->start([path, name]() {
            if (XattrComment::get(path) != name) {
                XattrComment::set(path, name); // hata yoksayılır (örn. xattr'suz FS)
            }
        });
    }

private:
    SharedState()
        : m_noXattr(qEnvironmentVariableIsSet("PROTONVIEW_NO_XATTR"))
    {
        m_reloadTimer.setSingleShot(true);
        m_reloadTimer.setInterval(500);
        connect(&m_reloadTimer, &QTimer::timeout, this, [this]() {
            m_loaded = false;
            ensureLoaded();
        });
        connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
            m_reloadTimer.start();
        });
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
            m_reloadTimer.start();
        });
    }

    void startLoad()
    {
        m_loading = true;
        QThreadPool::globalInstance()->start([this]() {
            const QHash<QString, QString> names = SteamApps::applicationNames();
            const QStringList entries = SteamApps::compatdataEntries();
            const QStringList watched = SteamApps::watchedPaths();
            QStringList synced;
            if (!m_noXattr) {
                for (const QString &entry : entries) {
                    QString appId;
                    if (!SteamApps::compatdataAppId(entry, &appId)) {
                        continue;
                    }
                    const QString name = names.value(appId);
                    if (name.isEmpty()) {
                        continue;
                    }
                    if (XattrComment::get(entry) != name) {
                        XattrComment::set(entry, name);
                    }
                    synced.append(entry);
                }
            }
            QMetaObject::invokeMethod(
                this,
                [this, names, watched, synced]() {
                    m_names = names;
                    m_syncedPaths = QSet<QString>(synced.constBegin(), synced.constEnd());
                    m_loaded = true;
                    m_loading = false;
                    m_loadedAt = QDateTime::currentDateTime();
                    m_watcher.removePaths(m_watcher.files());
                    m_watcher.removePaths(m_watcher.directories());
                    m_watcher.addPaths(watched);
                },
                Qt::QueuedConnection);
        });
    }

    QHash<QString, QString> m_names;
    QSet<QString> m_syncedPaths;
    QDateTime m_loadedAt;
    bool m_loading = false;
    bool m_loaded = false;
    bool m_noXattr = false;
    QFileSystemWatcher m_watcher;
    QTimer m_reloadTimer;
};
}

ProtonViewOverlayPlugin::ProtonViewOverlayPlugin(QObject *parent)
    : KOverlayIconPlugin(parent)
{
}

QStringList ProtonViewOverlayPlugin::getOverlays(const QUrl &item)
{
    // Hızlı yol: yalnızca yerel dosya ve yalnızca compatdata/AppID biçimi.
    // Disk erişimi yok; isim cache'i hazır olmasa bile amblem dönebilir,
    // çünkü amblemin anlamı "bu bir Proton prefix klasörü" kadardır —
    // uygulama adı comment xattr'ıyla ayrı kanaldan senkronlanır.
    if (!item.isLocalFile()) {
        return {};
    }
    const QString path = item.toLocalFile();
    QString appId;
    if (!SteamApps::compatdataAppId(path, &appId)) {
        return {};
    }
    SharedState *shared = SharedState::instance();
    shared->ensureLoaded();
    shared->queueCommentSync(path, appId);
    return {QStringLiteral("protonview")};
}

#include "overlayplugin.moc"
