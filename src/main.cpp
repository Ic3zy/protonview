// protonview CLI: Dolphin eklentisinin kullandığı eşlemenin doğrulanması,
// xattr senkronunun elle tetiklenmesi ve kaldırma temizliği için küçük araç.
//
//   protonview                  compatdata girdisi -> uygulama adı listesi
//   protonview --sync-comments  user.xdg.comment xattr'larını eşitler (Baloo gerektirir)
//   protonview --clear-comments bizim yazdığımız xattr'ları söker (kaldırma öncesi)
//   protonview --sync-directory Baloo'suz yol: ".directory" Comment yazar (Type sütunu)
//   protonview --clear-directory bizim yazdığımız ".directory" dosyalarını söker
#include "steamapps.h"
#include "xattrcomment.h"

#include <QCoreApplication>
#include <QFile>
#include <QTextStream>

#include <algorithm>

namespace
{
struct Entry {
    QString appId;
    QString name; // boşsa bilinmiyor
    QString path;
};

QList<Entry> collectEntries()
{
    const QHash<QString, QString> names = SteamApps::applicationNames();
    QList<Entry> entries;
    for (const QString &path : SteamApps::compatdataEntries()) {
        QString appId;
        if (SteamApps::compatdataAppId(path, &appId)) {
            entries.append({appId, names.value(appId), path});
        }
    }
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        return a.appId.toLongLong() < b.appId.toLongLong();
    });
    return entries;
}

void printUsage(QTextStream &out)
{
    out << "Kullanım: protonview [--sync-comments | --clear-comments | --sync-directory | --clear-directory]\n"
           "Hiçbir seçenek yoksa bilinen tüm compatdata eşlemelerini listeler.\n";
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    QTextStream err(stderr);
    const QStringList args = app.arguments().mid(1);

    if (args.contains(QStringLiteral("--help")) || args.contains(QStringLiteral("-h"))) {
        printUsage(out);
        return 0;
    }
    const bool sync = args.contains(QStringLiteral("--sync-comments"));
    const bool clear = args.contains(QStringLiteral("--clear-comments"));
    const bool dirSync = args.contains(QStringLiteral("--sync-directory"));
    const bool dirClear = args.contains(QStringLiteral("--clear-directory"));
    const int modeCount = int(sync) + int(clear) + int(dirSync) + int(dirClear);
    if (modeCount > 1) {
        err << "Hata: işlem bayrakları birlikte kullanılamaz.\n";
        return 2;
    }

    const QList<Entry> entries = collectEntries();

    if (modeCount == 0) {
        for (const Entry &entry : entries) {
            out << entry.appId << '\t' << (entry.name.isEmpty() ? QStringLiteral("(bilinmiyor)") : entry.name) << '\t' << entry.path << '\n';
        }
        out << "# " << entries.count() << " compatdata girdisi\n";
        return 0;
    }

    int changed = 0;
    int failed = 0;
    for (const Entry &entry : entries) {
        if (entry.name.isEmpty()) {
            continue;
        }
        if (sync) {
            if (XattrComment::get(entry.path) == entry.name) {
                continue;
            }
            if (XattrComment::set(entry.path, entry.name)) {
                ++changed;
            } else {
                ++failed;
                err << "Uyarı: xattr yazılamadı (dosya sistemi desteklemiyor olabilir): " << entry.path << '\n';
            }
        } else if (clear) { // yalnızca bizim yazacağımız değerle birebir eşitse sök
            if (XattrComment::get(entry.path) != entry.name) {
                continue;
            }
            if (XattrComment::remove(entry.path)) {
                ++changed;
            } else {
                ++failed;
                err << "Uyarı: xattr silinemedi: " << entry.path << '\n';
            }
        } else if (dirSync) {
            if (SteamApps::directoryComment(entry.path) == entry.name) {
                continue;
            }
            if (SteamApps::writeDirectoryComment(entry.path, entry.name)) {
                ++changed;
            } else {
                ++failed;
                err << "Uyarı: .directory yazılamadı: " << entry.path << '\n';
            }
        } else { // dirClear: yalnızca Comment'i bizim yazdığımız değer olan dosyayı sök
            if (SteamApps::directoryComment(entry.path) != entry.name) {
                continue;
            }
            if (QFile::remove(entry.path + QStringLiteral("/.directory"))) {
                ++changed;
            } else {
                ++failed;
                err << "Uyarı: .directory silinemedi: " << entry.path << '\n';
            }
        }
    }
    const QString label = sync ? QStringLiteral("# Senkronlanan (xattr): ")
                               : clear ? QStringLiteral("# Temizlenen (xattr): ")
                               : dirSync ? QStringLiteral("# Yazılan (.directory): ")
                                         : QStringLiteral("# Silinen (.directory): ");
    out << label << changed << ", başarısız: " << failed << '\n';
    return failed > 0 ? 1 : 0;
}
