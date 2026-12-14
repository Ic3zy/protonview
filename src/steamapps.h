#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

// Steam kütüphane keşfi ve AppID -> uygulama adı eşlemesi.
//
// Bu sınıf tamamen durumssuzdur: her fonksiyon diski o anki hâliyle okur.
// Cache/TTL sorumluluğu çağırandadır (Dolphin plugin'i shared state içinde tutar,
// CLI aracı tek seferlik çalışır). Böylece hem plugin hem CLI hem testler aynı
// kodu kullanır.
class SteamApps
{
public:
    // Steam kök adayları. PROTONVIEW_STEAM_ROOTS (':' ile ayrılmış) ayarlıysa
    // yalnızca onlar kullanılır; değilse ~/.local/share/Steam ve ~/.steam/steam.
    // Yollar kanonikleştirilip tekilleştirilir ve yalnızca var olan dizinler döner.
    static QStringList steamRoots();

    // Verilen Steam kökü için tüm kütüphane yolları (libraryfolders.vdf'teki
    // "path" değerleri). Dosya yoksa/parse edilemezse kökün kendisi döner.
    static QStringList libraryFolders(const QString &steamRoot);

    // AppID (compatdata klasör adı) -> uygulama adı.
    // Kaynaklar: her kütüphanedeki appmanifest_*.acf, her kullanıcı için
    // userdata/*/config/shortcuts.vdf. Aynı AppID iki kaynaktan gelirse .acf kazanır.
    static QHash<QString, QString> applicationNames();

    // Var olan .../steamapps/compatdata dizinlerinin tam yolları.
    static QStringList compatdataFolders();

    // compatdata altındaki tüm girdilerin (klasörlerin) tam yolları.
    static QStringList compatdataEntries();

    // Cache tazeleme için izlenmesi gereken dosya/dizinler (kütüphane vdf'leri,
    // steamapps dizinleri, userdata/*/config dizinleri).
    static QStringList watchedPaths();

    // localPath ".../steamapps/compatdata/<rakam>" biçimindeyse true döner;
    // appId verilmişse klasör adını (AppID) oraya yazar. Disk erişimi yapmaz.
    static bool compatdataAppId(const QString &localPath, QString *appId = nullptr);

    // Baloo kapalıyken isim göstermenin opt-in yolu: klasöre gizli bir
    // ".directory" dosyası yazar; Dolphin bunun Comment değerini Details
    // görünümündeki Type sütununda gösterir (KFileItem::mimeComment).
    // Varsayılan kapalıdır; yalnızca CLI (--sync-directory) kullanır.
    // "(Uygulama Adı) AppID" biçiminde görünen ad üretir (worker bunu
    // UDS_DISPLAY_NAME olarak yazar). Eşleşme yoksa ya da isim bilinmiyorsa
    // boş döner. names: applicationNames() çıktısı (worker cache'inden gelir).
    static QString compatdataDisplayName(const QString &localPath, const QHash<QString, QString> &names);

    static bool writeDirectoryComment(const QString &entryPath, const QString &name);
    // ".directory" dosyasının Comment değeri; dosya/yorum yoksa boş döner.
    static QString directoryComment(const QString &entryPath);
};
