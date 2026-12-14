#include "steamapps.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QVariantMap>

#include <QtEndian>

namespace
{
// --- Küçük, özel amaçlı Valve KeyValues (VDF) metin ayrıştırıcısı ----------
// Yalnızca gerçek dosyalardaki yapıyı destekler: quoted/bare string anahtarlar,
// { } blokları, // yorumları ve \" \\ escape'leri. Genel bir VDF kütüphanesi
// yazmıyoruz; libraryfolders.vdf ve appmanifest_*.acf için yeterli.

class VdfTextParser
{
public:
    explicit VdfTextParser(const QString &text)
        : m_text(text)
    {
    }

    // En üst seviye haritayı döner; parse tamamen başarısızsa boş harita.
    QVariantMap parse()
    {
        QVariantMap result;
        parseInto(result);
        return result;
    }

private:
    void skipWhitespaceAndComments()
    {
        while (m_pos < m_text.size()) {
            const QChar c = m_text.at(m_pos);
            if (c.isSpace()) {
                ++m_pos;
                continue;
            }
            if (c == QLatin1Char('/') && m_pos + 1 < m_text.size() && m_text.at(m_pos + 1) == QLatin1Char('/')) {
                while (m_pos < m_text.size() && m_text.at(m_pos) != QLatin1Char('\n')) {
                    ++m_pos;
                }
                continue;
            }
            break;
        }
    }

    QString parseString()
    {
        skipWhitespaceAndComments();
        QString result;
        if (m_pos >= m_text.size()) {
            return result;
        }
        if (m_text.at(m_pos) == QLatin1Char('"')) {
            ++m_pos;
            while (m_pos < m_text.size()) {
                const QChar c = m_text.at(m_pos++);
                if (c == QLatin1Char('\\') && m_pos < m_text.size()) {
                    result += m_text.at(m_pos++);
                } else if (c == QLatin1Char('"')) {
                    break;
                } else {
                    result += c;
                }
            }
        } else {
            const int start = m_pos;
            while (m_pos < m_text.size()) {
                const QChar c = m_text.at(m_pos);
                if (c.isSpace() || c == QLatin1Char('{') || c == QLatin1Char('}')) {
                    break;
                }
                ++m_pos;
            }
            result = m_text.mid(start, m_pos - start);
        }
        return result;
    }

    void parseInto(QVariantMap &out)
    {
        while (true) {
            skipWhitespaceAndComments();
            if (m_pos >= m_text.size() || m_text.at(m_pos) == QLatin1Char('}')) {
                ++m_pos; // kapanış (ya da EOF): çağıran için güvenli fazladan adım
                return;
            }
            const QString key = parseString();
            if (key.isEmpty()) {
                return;
            }
            skipWhitespaceAndComments();
            if (m_pos < m_text.size() && m_text.at(m_pos) == QLatin1Char('{')) {
                ++m_pos;
                QVariantMap child;
                parseInto(child);
                out.insert(key, child);
            } else {
                out.insert(key, parseString());
            }
        }
    }

    const QString &m_text;
    int m_pos = 0;
};

QVariantMap parseVdfFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return VdfTextParser(QString::fromUtf8(file.readAll())).parse();
}

// --- İkili shortcuts.vdf ayrıştırıcısı -------------------------------------
// Biçim: tip baytı + anahtar (NUL-sonlu) + değer. Tipler:
//   0x00 node başlangıcı, 0x01 string, 0x02 int32, 0x07/0x0A 64-bit (atlanır),
//   0x08 node sonu. Kök "shortcuts" altında sayısal isimli her node bir kısayoldur;
//   ondan doğrudan appid/AppName alanları okunur (iç içe "tags" node'u yoksayılır).
QHash<QString, QString> parseShortcutsVdf(const QByteArray &data)
{
    QHash<QString, QString> result;
    struct Frame {
        QString name;
        QString parent;
        bool hasAppId = false;
        quint32 appId = 0;
        QString appName;
    };
    QVector<Frame> stack;
    int pos = 0;
    auto readCString = [&data, &pos]() -> QString {
        const int end = data.indexOf('\0', pos);
        if (end < 0) {
            pos = data.size();
            return {};
        }
        const QString value = QString::fromUtf8(data.constData() + pos, end - pos);
        pos = end + 1;
        return value;
    };

    while (pos < data.size()) {
        const auto type = static_cast<uchar>(data.at(pos++));
        if (type == 0x08) {
            if (!stack.isEmpty()) {
                const Frame frame = stack.takeLast();
                if (frame.parent == QLatin1String("shortcuts") && frame.hasAppId && !frame.appName.isEmpty()) {
                    result.insert(QString::number(frame.appId), frame.appName);
                }
            }
            continue;
        }
        if (type == 0x00) {
            Frame frame;
            frame.name = readCString();
            frame.parent = stack.isEmpty() ? QString() : stack.last().name;
            stack.push_back(frame);
            continue;
        }
        // Değerli tipler: önce anahtar.
        const QString key = readCString();
        if (type == 0x01) {
            const QString value = readCString();
            if (!stack.isEmpty() && key == QLatin1String("AppName")) {
                stack.last().appName = value;
            }
        } else if (type == 0x02) {
            if (pos + 4 > data.size()) {
                break;
            }
            const qint32 value = qFromLittleEndian<qint32>(reinterpret_cast<const uchar *>(data.constData() + pos));
            pos += 4;
            if (!stack.isEmpty() && key == QLatin1String("appid")) {
                stack.last().hasAppId = true;
                stack.last().appId = static_cast<quint32>(value);
            }
        } else if (type == 0x07 || type == 0x0A) {
            pos += 8; // int64/uint64: bu alanları kullanmıyoruz
        } else {
            break; // bilinmeyen tip: bu dosyanın geri kalanına güvenme
        }
    }
    return result;
}

QString canonicalOrAbsolute(const QString &path)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(path) : canonical;
}

QStringList existingUnique(const QStringList &paths)
{
    QStringList result;
    for (const QString &path : paths) {
        const QString clean = canonicalOrAbsolute(path);
        if (QFileInfo(clean).isDir() && !result.contains(clean)) {
            result.append(clean);
        }
    }
    return result;
}
}

QStringList SteamApps::steamRoots()
{
    QStringList candidates;
    const QString overrideRoots = qEnvironmentVariable("PROTONVIEW_STEAM_ROOTS");
    if (!overrideRoots.isEmpty()) {
        candidates = overrideRoots.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    } else {
        const QString home = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
        candidates = {home + QStringLiteral("/.local/share/Steam"), home + QStringLiteral("/.steam/steam")};
    }
    return existingUnique(candidates);
}

QStringList SteamApps::libraryFolders(const QString &steamRoot)
{
    QStringList result;
    const QVariantMap root = parseVdfFile(steamRoot + QStringLiteral("/steamapps/libraryfolders.vdf"));
    const QVariantMap libraries = root.value(QStringLiteral("libraryfolders")).toMap();
    for (auto it = libraries.constBegin(); it != libraries.constEnd(); ++it) {
        const QString path = it.value().toMap().value(QStringLiteral("path")).toString();
        if (!path.isEmpty()) {
            result.append(path);
        }
    }
    if (result.isEmpty()) {
        result.append(steamRoot);
    }
    return existingUnique(result);
}

QHash<QString, QString> SteamApps::applicationNames()
{
    QHash<QString, QString> names;
    const QStringList roots = steamRoots();

    // 1) Kurulu oyunlar: appmanifest_*.acf (kütüphane başına).
    for (const QString &root : roots) {
        for (const QString &library : libraryFolders(root)) {
            const QDir steamappsDir(library + QStringLiteral("/steamapps"));
            const QStringList manifests = steamappsDir.entryList({QStringLiteral("appmanifest_*.acf")}, QDir::Files);
            for (const QString &manifestName : manifests) {
                const QVariantMap state = parseVdfFile(steamappsDir.absoluteFilePath(manifestName))
                                              .value(QStringLiteral("AppState"))
                                              .toMap();
                const QString name = state.value(QStringLiteral("name")).toString();
                QString appId = state.value(QStringLiteral("appid")).toString();
                if (appId.isEmpty()) {
                    // appmanifest_<appid>.acf dosya adından yedekle.
                    appId = manifestName.mid(QStringLiteral("appmanifest_").size());
                    appId.chop(QStringLiteral(".acf").size());
                }
                if (!appId.isEmpty() && !name.isEmpty()) {
                    names.insert(appId, name);
                }
            }
        }
    }

    // 2) Non-Steam kısayollar: userdata/<kullanıcı>/config/shortcuts.vdf.
    // .acf'de zaten bulunan AppID üzerine yazılmaz.
    for (const QString &root : roots) {
        const QDir usersDir(root + QStringLiteral("/userdata"));
        const QStringList users = usersDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &user : users) {
            QFile file(usersDir.absoluteFilePath(user + QStringLiteral("/config/shortcuts.vdf")));
            if (!file.open(QIODevice::ReadOnly)) {
                continue;
            }
            const QHash<QString, QString> shortcuts = parseShortcutsVdf(file.readAll());
            for (auto it = shortcuts.constBegin(); it != shortcuts.constEnd(); ++it) {
                if (!names.contains(it.key())) {
                    names.insert(it.key(), it.value());
                }
            }
        }
    }
    return names;
}

QStringList SteamApps::compatdataFolders()
{
    QStringList result;
    for (const QString &root : steamRoots()) {
        for (const QString &library : libraryFolders(root)) {
            const QString path = library + QStringLiteral("/steamapps/compatdata");
            if (QFileInfo(path).isDir()) {
                result.append(path);
            }
        }
    }
    return result;
}

QStringList SteamApps::compatdataEntries()
{
    QStringList result;
    for (const QString &folder : compatdataFolders()) {
        const QDir dir(folder);
        for (const QFileInfo &info : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            result.append(info.absoluteFilePath());
        }
    }
    return result;
}

QStringList SteamApps::watchedPaths()
{
    QStringList result;
    for (const QString &root : steamRoots()) {
        result.append(root + QStringLiteral("/steamapps/libraryfolders.vdf"));
        for (const QString &library : libraryFolders(root)) {
            result.append(library + QStringLiteral("/steamapps"));
        }
        const QDir usersDir(root + QStringLiteral("/userdata"));
        for (const QString &user : usersDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            result.append(usersDir.absoluteFilePath(user + QStringLiteral("/config")));
        }
    }
    QStringList existing = result;
    existing.removeIf([](const QString &path) {
        return !QFileInfo::exists(path);
    });
    return existing;
}

bool SteamApps::compatdataAppId(const QString &localPath, QString *appId)
{
    const QStringList parts = QDir::cleanPath(localPath).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() < 3) {
        return false;
    }
    const QString &name = parts.at(parts.size() - 1);
    if (parts.at(parts.size() - 2) != QLatin1String("compatdata") || parts.at(parts.size() - 3) != QLatin1String("steamapps")) {
        return false;
    }
    bool allDigits = !name.isEmpty();
    for (const QChar c : name) {
        allDigits &= c.isDigit();
    }
    if (!allDigits) {
        return false;
    }
    if (appId) {
        *appId = name;
    }
    return true;
}

QString SteamApps::compatdataDisplayName(const QString &localPath, const QHash<QString, QString> &names)
{
    if (!localPath.contains(QStringLiteral("/steamapps/compatdata/"))) {
        return {};
    }
    QString appId;
    if (!compatdataAppId(localPath, &appId)) {
        return {};
    }
    const auto it = names.constFind(appId);
    if (it == names.constEnd() || it.value().isEmpty()) {
        return {};
    }
    return QStringLiteral("(%1) %2").arg(it.value(), appId);
}

bool SteamApps::writeDirectoryComment(const QString &entryPath, const QString &name)
{
    // Uygulama adlarındaki gerçekçi karakterler sorunsuz; yine de KConfig
    // kaçışlarını uygula (satır sonu, ters eğik çizgi, noktalı virgül).
    QString escaped = name;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('\n'), QStringLiteral("\\n")).replace(QLatin1Char(';'), QStringLiteral("\\;"));
    const QString content = QStringLiteral("[Desktop Entry]\nComment=%1\nType=Directory\n").arg(escaped);
    QFile file(entryPath + QStringLiteral("/.directory"));
    return file.open(QIODevice::WriteOnly | QIODevice::Text) && file.write(content.toUtf8()) == content.toUtf8().size();
}

QString SteamApps::directoryComment(const QString &entryPath)
{
    QFile file(entryPath + QStringLiteral("/.directory"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    const QStringList lines = QString::fromUtf8(file.readAll()).split(QChar('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1String("Comment="))) {
            QString value = line.mid(8);
            value.replace(QStringLiteral("\\n"), QStringLiteral("\n")).replace(QStringLiteral("\\;"), QStringLiteral(";")).replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
            return value;
        }
    }
    return {};
}
