#pragma once

#include <QHash>
#include <QString>

#include <kio/global.h>
#include <kio/udsentry.h>
#include <kio/workerbase.h>

// file:// protokolü için yerel dosya worker'ı.
//
// Neden var: Dolphin'de görünen ad (KFileItem::text) yalnızca KIO worker'ın
// yazdığı UDS_DISPLAY_NAME'den gelir; resmi plugin'ler liste adını
// değiştiremez. Bu worker, .../steamapps/compatdata/<appid> girdilerinde
// görünen adı "(Uygulama Adı) AppID" yapar; gerisi gerçek kio_file davranışını
// sadık biçimde yerel FS üzerinde yeniden uygular (stat/listDir/get/put/
// copy/del/mkdir/rename/truncate/chmod/setModificationTime/symlink/mimetype).
//
// Bilinen farklar (gerçek worker'a göre): ACL alanları verilmez (Özellikler
// ACL sekmesi boş kalır). Worker,
// yalnızca QT_PLUGIN_PATH bu plugin'i içerdiği sürece devreye girer;
// kaldırılması = .so dosyasını silmek (protokol gerçek worker'a döner).
class QFile;

class ProtonViewFileWorker : public QObject, public KIO::WorkerBase
{
    Q_OBJECT
public:
    ProtonViewFileWorker(const QByteArray &pool, const QByteArray &app);
    ~ProtonViewFileWorker() override;

    KIO::WorkerResult stat(const QUrl &url) override;
    KIO::WorkerResult listDir(const QUrl &url) override;
    KIO::WorkerResult get(const QUrl &url) override;
    KIO::WorkerResult put(const QUrl &url, int permissions, KIO::JobFlags flags) override;
    KIO::WorkerResult copy(const QUrl &src, const QUrl &dest, int mode, KIO::JobFlags flags) override;
    KIO::WorkerResult del(const QUrl &url, bool isfile) override;
    KIO::WorkerResult mkdir(const QUrl &url, int permissions) override;
    KIO::WorkerResult rename(const QUrl &src, const QUrl &dest, KIO::JobFlags flags) override;
    KIO::WorkerResult symlink(const QString &target, const QUrl &dest, KIO::JobFlags flags) override;
    KIO::WorkerResult truncate(KIO::filesize_t size) override;
    KIO::WorkerResult chmod(const QUrl &url, int permissions) override;
    KIO::WorkerResult setModificationTime(const QUrl &url, const QDateTime &mtime) override;
    KIO::WorkerResult mimetype(const QUrl &url) override;
    KIO::WorkerResult open(const QUrl &url, QIODevice::OpenMode mode) override;
    KIO::WorkerResult read(KIO::filesize_t size) override;
    KIO::WorkerResult write(const QByteArray &data) override;
    KIO::WorkerResult seek(KIO::filesize_t offset) override;
    KIO::WorkerResult close() override;

private:
    KIO::StatDetails statDetails() const;
    bool makeEntry(const QString &path, const QString &name, KIO::UDSEntry &entry, bool *isDir = nullptr);
    void applyDisplayName(KIO::UDSEntry &entry, const QString &fullPath);
    bool urlToLocalPath(const QUrl &url, QString &path); // false = redirection gönderildi, caller pass() dönmeli
    static QHash<QString, QString> cachedNames();
    void closeFile();

    QFile *m_file = nullptr; // FileJob (open/read/write/seek/truncate) için
};
