#define _GNU_SOURCE 1

#include "fileworker.h"

#include "steamapps.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QMutex>
#include <QMutexLocker>
#include <QSysInfo>
#include <QUrl>

#include <kio/workerfactory.h>

#include <cerrno>
#include <climits>
#include <cstring>
#include <functional>

#if defined(Q_OS_LINUX)
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
KIO::WorkerResult failNow(int code, const QString &path)
{
    return KIO::WorkerResult::fail(code, path);
}
}

ProtonViewFileWorker::ProtonViewFileWorker(const QByteArray &pool, const QByteArray &app)
    : KIO::WorkerBase(QStringLiteral("file").toUtf8(), pool, app)
{
}

ProtonViewFileWorker::~ProtonViewFileWorker()
{
    closeFile();
}

void ProtonViewFileWorker::closeFile()
{
    delete m_file;
    m_file = nullptr;
}

QHash<QString, QString> ProtonViewFileWorker::cachedNames()
{
    static QMutex mutex;
    static QHash<QString, QString> names;
    static QDateTime loadedAt;
    QMutexLocker lock(&mutex);
    const QDateTime now = QDateTime::currentDateTime();
    if (!loadedAt.isValid() || loadedAt.secsTo(now) > 180) {
        names = SteamApps::applicationNames();
        loadedAt = now;
    }
    return names;
}

KIO::StatDetails ProtonViewFileWorker::statDetails() const
{
    const QString details = metaData(QStringLiteral("details"));
    return details.isEmpty() ? KIO::StatDefaultDetails : static_cast<KIO::StatDetails>(details.toInt());
}

bool ProtonViewFileWorker::urlToLocalPath(const QUrl &url, QString &path)
{
    const QString host = url.host();
    if (host.isEmpty()) {
        path = url.toLocalFile();
        return true;
    }
    if (host == QLatin1String("localhost") || host == QSysInfo::machineHostName()) {
        redirection(url.adjusted(QUrl::RemoveAuthority));
        return false;
    }
    QUrl redir(url);
    redir.setScheme(configValue(QStringLiteral("DefaultRemoteProtocol"), QStringLiteral("smb")));
    redirection(redir);
    return false;
}

void ProtonViewFileWorker::applyDisplayName(KIO::UDSEntry &entry, const QString &fullPath)
{
    if (!fullPath.contains(QStringLiteral("/steamapps/compatdata/"))) {
        return; // hızlı ret: normal listelerde hiç dokunma
    }
    const QString display = SteamApps::compatdataDisplayName(fullPath, cachedNames());
    if (!display.isEmpty()) {
        entry.replace(KIO::UDSEntry::UDS_DISPLAY_NAME, display);
    }
}

#if defined(Q_OS_LINUX)
namespace
{
bool makeEntryImpl(const QString &path, const QString &name, KIO::StatDetails details, KIO::UDSEntry &entry, bool *isDir)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct stat lst {};
    if (::lstat(encoded.constData(), &lst) != 0) {
        return false;
    }
    const bool isLink = S_ISLNK(lst.st_mode);
    struct stat fol {};
    const bool hasFol = ::stat(encoded.constData(), &fol) == 0;
    const bool broken = isLink && !hasFol;
    const struct stat &buff = hasFol ? fol : lst;
    const mode_t type = buff.st_mode & S_IFMT;
    if (isDir) {
        *isDir = S_ISDIR(type);
    }

    const bool wantBasic = details & KIO::StatBasic;
    entry.replace(KIO::UDSEntry::UDS_NAME, name);
    if (isLink && (wantBasic || (details & KIO::StatResolveSymlink))) {
        char target[PATH_MAX];
        const ssize_t len = ::readlink(encoded.constData(), target, sizeof(target) - 1);
        if (len >= 0) {
            target[len] = '\0';
            entry.replace(KIO::UDSEntry::UDS_LINK_DEST, KIO::decodeFileName(target));
        } else {
            entry.replace(KIO::UDSEntry::UDS_LINK_DEST, QStringLiteral("Dummy Link Target"));
        }
    }
    if (wantBasic) {
        entry.replace(KIO::UDSEntry::UDS_FILE_TYPE, static_cast<long long>(type));
        entry.replace(KIO::UDSEntry::UDS_ACCESS, broken ? 0777 : static_cast<long long>(buff.st_mode & 07777));
        entry.replace(KIO::UDSEntry::UDS_SIZE, broken ? 0LL : static_cast<long long>(buff.st_size));
    }
    if (details & KIO::StatUser) {
        entry.replace(KIO::UDSEntry::UDS_LOCAL_USER_ID, static_cast<long long>(buff.st_uid));
        entry.replace(KIO::UDSEntry::UDS_LOCAL_GROUP_ID, static_cast<long long>(buff.st_gid));
    }
    if (details & KIO::StatTime) {
        entry.replace(KIO::UDSEntry::UDS_MODIFICATION_TIME, static_cast<long long>(buff.st_mtim.tv_sec));
        entry.replace(KIO::UDSEntry::UDS_ACCESS_TIME, static_cast<long long>(buff.st_atim.tv_sec));
        if (details & KIO::StatTimeNsOffset) {
            entry.replace(KIO::UDSEntry::UDS_MODIFICATION_TIME_NS_OFFSET, static_cast<long long>(buff.st_mtim.tv_nsec));
            entry.replace(KIO::UDSEntry::UDS_ACCESS_TIME_NS_OFFSET, static_cast<long long>(buff.st_atim.tv_nsec));
        }
        struct statx stx {};
        if (::statx(AT_FDCWD, encoded.constData(), isLink && !hasFol ? AT_SYMLINK_NOFOLLOW : 0, STATX_BTIME, &stx) == 0
            && (stx.stx_mask & STATX_BTIME)) {
            entry.replace(KIO::UDSEntry::UDS_CREATION_TIME, static_cast<long long>(stx.stx_btime.tv_sec));
            if (details & KIO::StatTimeNsOffset) {
                entry.replace(KIO::UDSEntry::UDS_CREATION_TIME_NS_OFFSET, static_cast<long long>(stx.stx_btime.tv_nsec));
            }
        }
    }
    if (details & KIO::StatInode) {
        entry.replace(KIO::UDSEntry::UDS_DEVICE_ID, static_cast<long long>(buff.st_dev));
        entry.replace(KIO::UDSEntry::UDS_INODE, static_cast<long long>(buff.st_ino));
    }
    if (details & KIO::StatSizeOnDisk) {
        entry.replace(KIO::UDSEntry::UDS_SIZE_ON_DISK, broken ? 0LL : static_cast<long long>(buff.st_blocks) * 512);
    }
    return true;
}
}
#endif

bool ProtonViewFileWorker::makeEntry(const QString &path, const QString &name, KIO::UDSEntry &entry, bool *isDir)
{
#if defined(Q_OS_LINUX)
    return makeEntryImpl(path, name, statDetails(), entry, isDir);
#else
    Q_UNUSED(path)
    Q_UNUSED(name)
    Q_UNUSED(entry)
    Q_UNUSED(isDir)
    return false;
#endif
}

KIO::WorkerResult ProtonViewFileWorker::stat(const QUrl &url)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass(); // redirection gönderildi
    }
    const QString cleanPath = QDir::cleanPath(path);
    KIO::UDSEntry entry;
    if (!makeEntry(cleanPath, QFileInfo(cleanPath).fileName(), entry)) {
        return failNow(errno == EACCES ? KIO::ERR_ACCESS_DENIED : KIO::ERR_DOES_NOT_EXIST, cleanPath);
    }
    applyDisplayName(entry, cleanPath);
    statEntry(entry);
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::listDir(const QUrl &url)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    const QByteArray encoded = QFile::encodeName(path);
    DIR *dp = ::opendir(encoded.constData());
    if (!dp) {
        switch (errno) {
        case ENOENT:
            return failNow(KIO::ERR_DOES_NOT_EXIST, path);
        case ENOTDIR:
            return failNow(KIO::ERR_IS_FILE, path);
        default:
            return failNow(KIO::ERR_CANNOT_ENTER_DIRECTORY, path);
        }
    }
    const KIO::StatDetails details = statDetails();
    while (struct dirent *ep = ::readdir(dp)) {
        if (wasKilled()) {
            ::closedir(dp);
            return KIO::WorkerResult::pass();
        }
        const QString filename = KIO::decodeFileName(ep->d_name);
        KIO::UDSEntry entry;
        const QString fullPath = QDir(path).filePath(filename);
        if (details == KIO::StatBasic) {
            entry.replace(KIO::UDSEntry::UDS_NAME, filename);
            mode_t type = 0;
#if defined(_DIRENT_HAVE_D_TYPE)
            if (ep->d_type == DT_DIR) {
                type = S_IFDIR;
            } else if (ep->d_type == DT_LNK) {
                type = S_IFLNK;
            } else if (ep->d_type != DT_UNKNOWN) {
                type = S_IFREG;
            }
#endif
            if (type == 0) {
                struct stat buff {};
                if (::lstat(QFile::encodeName(fullPath).constData(), &buff) != 0) {
                    continue;
                }
                type = buff.st_mode & S_IFMT;
            }
            entry.replace(KIO::UDSEntry::UDS_FILE_TYPE, static_cast<long long>(type == S_IFDIR ? S_IFDIR : S_IFREG));
            if (type == S_IFLNK) {
                entry.replace(KIO::UDSEntry::UDS_LINK_DEST, QStringLiteral("Dummy Link Target"));
            }
        } else {
            if (!makeEntry(fullPath, filename, entry)) {
                continue;
            }
        }
        applyDisplayName(entry, fullPath);
        listEntry(entry);
    }
    ::closedir(dp);
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::get(const QUrl &url)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    struct stat buff {};
    if (::stat(QFile::encodeName(path).constData(), &buff) != 0) {
        return failNow(errno == EACCES ? KIO::ERR_ACCESS_DENIED : KIO::ERR_DOES_NOT_EXIST, path);
    }
    if (S_ISDIR(buff.st_mode)) {
        return failNow(KIO::ERR_IS_DIRECTORY, path);
    }
    if (!S_ISREG(buff.st_mode)) {
        return failNow(KIO::ERR_CANNOT_OPEN_FOR_READING, path);
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return failNow(KIO::ERR_CANNOT_OPEN_FOR_READING, path);
    }
    const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
    mimeType(mime.isEmpty() ? QStringLiteral("application/octet-stream") : mime);
    totalSize(static_cast<quint64>(buff.st_size));

    KIO::filesize_t processed = 0;
    QString resume = metaData(QStringLiteral("range-start"));
    if (resume.isEmpty()) {
        resume = metaData(QStringLiteral("resume"));
    }
    bool resumeOk = false;
    const KIO::fileoffset_t offset = resume.toLongLong(&resumeOk);
    if (resumeOk && offset > 0 && offset < buff.st_size && file.seek(offset)) {
        canResume();
        processed = static_cast<KIO::filesize_t>(offset);
    }
    constexpr int chunk = 32 * 1024;
    QByteArray array;
    while (true) {
        if (wasKilled()) {
            return KIO::WorkerResult::pass();
        }
        array = QByteArray(chunk, Qt::Uninitialized);
        const qint64 n = file.read(array.data(), chunk);
        if (n < 0) {
            return failNow(KIO::ERR_CANNOT_READ, path);
        }
        if (n == 0) {
            break;
        }
        array.resize(n);
        data(array);
        processed += static_cast<KIO::filesize_t>(n);
        processedSize(processed);
    }
    data(QByteArray());
    processedSize(static_cast<KIO::filesize_t>(buff.st_size));
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::put(const QUrl &url, int permissions, KIO::JobFlags flags)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    Q_UNUSED(permissions)
    Q_UNUSED(flags)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    struct stat buff {};
    const bool exists = ::lstat(QFile::encodeName(path).constData(), &buff) == 0;
    const bool resume = (flags & KIO::Resume) && exists && S_ISREG(buff.st_mode);
    if (exists && !(flags & KIO::Overwrite) && !resume) {
        return failNow(S_ISDIR(buff.st_mode) ? KIO::ERR_DIR_ALREADY_EXIST : KIO::ERR_FILE_ALREADY_EXIST, path);
    }
    QFile file(path);
    bool opened = false;
    qint64 totalWritten = 0;
    while (true) {
        dataReq();
        QByteArray buffer;
        const int result = readData(buffer);
        if (result < 0) {
            return failNow(KIO::ERR_CANNOT_WRITE, path);
        }
        if (!opened) {
            QIODevice::OpenMode mode = QIODevice::WriteOnly;
            if (resume) {
                mode |= QIODevice::Append;
            } else {
                mode |= QIODevice::Truncate;
            }
            if (!file.open(mode)) {
                return failNow(resume ? KIO::ERR_CANNOT_OPEN_FOR_WRITING : KIO::ERR_CANNOT_TRUNCATE, path);
            }
            opened = true;
            if (permissions != -1) {
                ::fchmod(file.handle(), permissions & 07777);
            }
        }
        if (result == 0) {
            break;
        }
        if (wasKilled()) {
            file.close();
            return KIO::WorkerResult::pass();
        }
        const qint64 n = file.write(buffer);
        if (n < 0) {
            const int code = file.error() == QFileDevice::ResourceError ? KIO::ERR_DISK_FULL : KIO::ERR_CANNOT_WRITE;
            file.close();
            return failNow(code, path);
        }
        totalWritten += n;
        written(static_cast<KIO::filesize_t>(totalWritten));
    }
    file.close();
    return KIO::WorkerResult::pass();
#endif
}

namespace
{
#if defined(Q_OS_LINUX)
// Tek dosyayı kopyalar (copy_file_range + fallback). Dönen: yazılan bayt ya da -1.
qint64 copyOneFile(const QString &src, const QString &dest, bool &killed, const std::function<bool()> &wasKilledFn)
{
    const int inFd = ::open(QFile::encodeName(src).constData(), O_RDONLY);
    if (inFd < 0) {
        return -1;
    }
    const int outFd = ::open(QFile::encodeName(dest).constData(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (outFd < 0) {
        ::close(inFd);
        return -1;
    }
    qint64 total = 0;
    bool useRange = true;
    while (true) {
        if (wasKilledFn()) {
            killed = true;
            break;
        }
        ssize_t n;
        if (useRange) {
            n = ::copy_file_range(inFd, nullptr, outFd, nullptr, 1024 * 1024, 0);
            if (n < 0 && (errno == EXDEV || errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP)) {
                useRange = false;
                continue;
            }
        } else {
            char buf[64 * 1024];
            n = ::read(inFd, buf, sizeof(buf));
            if (n > 0) {
                ssize_t off = 0;
                while (off < n) {
                    const ssize_t w = ::write(outFd, buf + off, n - off);
                    if (w < 0) {
                        n = -1;
                        break;
                    }
                    off += w;
                }
            }
        }
        if (n < 0) {
            total = -1;
            break;
        }
        if (n == 0) {
            break;
        }
        total += n;
    }
    ::close(inFd);
    ::close(outFd);
    return total;
}

qint64 treeFileBytes(const QString &root)
{
    qint64 total = 0;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}
}
#endif

KIO::WorkerResult ProtonViewFileWorker::copy(const QUrl &srcUrl, const QUrl &destUrl, int mode, KIO::JobFlags flags)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(srcUrl)
    Q_UNUSED(destUrl)
    Q_UNUSED(mode)
    Q_UNUSED(flags)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, srcUrl.toDisplayString());
#else
    QString src;
    QString dest;
    if (!urlToLocalPath(srcUrl, src) || !urlToLocalPath(destUrl, dest)) {
        return KIO::WorkerResult::pass();
    }
    struct stat srcBuff {};
    if (::lstat(QFile::encodeName(src).constData(), &srcBuff) != 0) {
        return failNow(KIO::ERR_DOES_NOT_EXIST, src);
    }
    struct stat destBuff {};
    const bool destExists = ::lstat(QFile::encodeName(dest).constData(), &destBuff) == 0;
    if (destExists && !(flags & KIO::Overwrite)) {
        return failNow(S_ISDIR(destBuff.st_mode) ? KIO::ERR_DIR_ALREADY_EXIST : KIO::ERR_FILE_ALREADY_EXIST, dest);
    }
    const bool overwrite = flags & KIO::Overwrite;
    bool killed = false;
    qint64 processed = 0;

    std::function<bool(const QString &, const QString &)> copyTree = [&](const QString &s, const QString &d) -> bool {
        struct stat sb {};
        if (::lstat(QFile::encodeName(s).constData(), &sb) != 0) {
            return false;
        }
        if (S_ISLNK(sb.st_mode)) {
            char target[PATH_MAX];
            const ssize_t len = ::readlink(QFile::encodeName(s).constData(), target, sizeof(target) - 1);
            if (len < 0) {
                return false;
            }
            target[len] = '\0';
            if (::lstat(QFile::encodeName(d).constData(), &sb) == 0) {
                if (!overwrite) {
                    return false;
                }
                ::unlink(QFile::encodeName(d).constData());
            }
            return ::symlink(target, QFile::encodeName(d).constData()) == 0;
        }
        if (S_ISDIR(sb.st_mode)) {
            if (::mkdir(QFile::encodeName(d).constData(), 0755) != 0 && errno != EEXIST) {
                return false;
            }
            QDirIterator it(s, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            while (it.hasNext()) {
                it.next();
                if (wasKilled()) {
                    killed = true;
                    return false;
                }
                const QFileInfo info = it.fileInfo();
                if (!copyTree(info.absoluteFilePath(), QDir(d).filePath(info.fileName()))) {
                    return false;
                }
            }
            const mode_t perm = static_cast<mode_t>(mode >= 0 ? (mode & 07777) : (sb.st_mode & 07777));
            ::chmod(QFile::encodeName(d).constData(), perm);
            return true;
        }
        if (!S_ISREG(sb.st_mode)) {
            return false;
        }
        const qint64 n = copyOneFile(s, d, killed, [this]() {
            return wasKilled();
        });
        if (n < 0) {
            return false;
        }
        processed += n;
        processedSize(static_cast<quint64>(processed));
        const mode_t perm = static_cast<mode_t>(mode >= 0 ? (mode & 07777) : (sb.st_mode & 07777));
        ::chmod(QFile::encodeName(d).constData(), perm);
        return !killed;
    };

    const bool srcIsDir = S_ISDIR(srcBuff.st_mode);
    totalSize(static_cast<quint64>(srcIsDir ? treeFileBytes(src) : static_cast<long long>(srcBuff.st_size)));
    if (!copyTree(src, dest)) {
        if (killed) {
            return KIO::WorkerResult::pass();
        }
        return failNow(KIO::ERR_CANNOT_WRITE, dest);
    }
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::del(const QUrl &url, bool isfile)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    Q_UNUSED(isfile)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    struct stat buff {};
    if (::lstat(QFile::encodeName(path).constData(), &buff) != 0) {
        return failNow(KIO::ERR_DOES_NOT_EXIST, path);
    }
    const bool isDir = S_ISDIR(buff.st_mode) && !isfile;
    qint64 total = 1;
    if (isDir) {
        total = 0;
        QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            ++total;
        }
        totalSize(static_cast<quint64>(total));
    } else {
        totalSize(1);
    }
    qint64 done = 0;
    std::function<bool(const QString &)> removeTree = [&](const QString &p) -> bool {
        struct stat sb {};
        if (::lstat(QFile::encodeName(p).constData(), &sb) != 0) {
            return false;
        }
        if (S_ISDIR(sb.st_mode)) {
            const QDir dir(p);
            for (const QFileInfo &info : dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
                if (wasKilled()) {
                    return false;
                }
                if (!removeTree(info.absoluteFilePath())) {
                    return false;
                }
            }
            if (::rmdir(QFile::encodeName(p).constData()) != 0) {
                return false;
            }
        } else if (::unlink(QFile::encodeName(p).constData()) != 0) {
            return false;
        }
        processedSize(static_cast<quint64>(++done));
        return true;
    };
    if (!removeTree(path)) {
        if (wasKilled()) {
            return KIO::WorkerResult::pass();
        }
        return failNow(errno == EACCES ? KIO::ERR_ACCESS_DENIED : KIO::ERR_CANNOT_DELETE, path);
    }
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::mkdir(const QUrl &url, int permissions)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    Q_UNUSED(permissions)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    if (::mkdir(QFile::encodeName(path).constData(), 0777) != 0) {
        return failNow(errno == EEXIST ? KIO::ERR_DIR_ALREADY_EXIST : errno == ENOENT ? KIO::ERR_DOES_NOT_EXIST : KIO::ERR_CANNOT_MKDIR, path);
    }
    if (permissions != -1) {
        ::chmod(QFile::encodeName(path).constData(), permissions & 07777);
    }
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::rename(const QUrl &srcUrl, const QUrl &destUrl, KIO::JobFlags flags)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(srcUrl)
    Q_UNUSED(destUrl)
    Q_UNUSED(flags)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, srcUrl.toDisplayString());
#else
    QString src;
    QString dest;
    if (!urlToLocalPath(srcUrl, src) || !urlToLocalPath(destUrl, dest)) {
        return KIO::WorkerResult::pass();
    }
    struct stat buff {};
    if (::lstat(QFile::encodeName(dest).constData(), &buff) == 0 && !(flags & KIO::Overwrite)) {
        return failNow(S_ISDIR(buff.st_mode) ? KIO::ERR_DIR_ALREADY_EXIST : KIO::ERR_FILE_ALREADY_EXIST, dest);
    }
    if (::rename(QFile::encodeName(src).constData(), QFile::encodeName(dest).constData()) == 0) {
        return KIO::WorkerResult::pass();
    }
    if (errno != EXDEV) {
        return failNow(KIO::ERR_CANNOT_RENAME, src);
    }
    // Cihazlar arası taşıma: kopyala + sil (progress copy()'deki gibi)
    if (copy(srcUrl, destUrl, -1, flags).error() != 0) {
        return failNow(KIO::ERR_CANNOT_RENAME, src);
    }
    return del(srcUrl, !QFileInfo(src).isDir());
#endif
}

KIO::WorkerResult ProtonViewFileWorker::symlink(const QString &target, const QUrl &destUrl, KIO::JobFlags flags)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(target)
    Q_UNUSED(destUrl)
    Q_UNUSED(flags)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, destUrl.toDisplayString());
#else
    Q_UNUSED(flags)
    QString dest;
    if (!urlToLocalPath(destUrl, dest)) {
        return KIO::WorkerResult::pass();
    }
    if (::symlink(target.toUtf8().constData(), QFile::encodeName(dest).constData()) != 0) {
        return failNow(errno == EEXIST ? KIO::ERR_FILE_ALREADY_EXIST : KIO::ERR_CANNOT_WRITE, dest);
    }
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::chmod(const QUrl &url, int permissions)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    Q_UNUSED(permissions)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    if (::chmod(QFile::encodeName(path).constData(), permissions & 07777) != 0) {
        return failNow(errno == ENOENT ? KIO::ERR_DOES_NOT_EXIST : KIO::ERR_CANNOT_CHMOD, path);
    }
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::setModificationTime(const QUrl &url, const QDateTime &mtime)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    Q_UNUSED(mtime)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    struct stat buff {};
    if (::stat(QFile::encodeName(path).constData(), &buff) != 0) {
        return failNow(KIO::ERR_DOES_NOT_EXIST, path);
    }
    struct timespec times[2];
    times[0] = buff.st_atim;
    times[1].tv_sec = mtime.toSecsSinceEpoch();
    times[1].tv_nsec = static_cast<long>(mtime.time().msec()) * 1000000L;
    if (::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), times, 0) != 0) {
        return failNow(KIO::ERR_CANNOT_WRITE, path);
    }
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::mimetype(const QUrl &url)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    struct stat buff {};
    if (::stat(QFile::encodeName(path).constData(), &buff) != 0) {
        return failNow(KIO::ERR_DOES_NOT_EXIST, path);
    }
    if (S_ISDIR(buff.st_mode)) {
        mimeType(QStringLiteral("inode/directory"));
        return KIO::WorkerResult::pass();
    }
    const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
    mimeType(mime.isEmpty() ? QStringLiteral("application/octet-stream") : mime);
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::open(const QUrl &url, QIODevice::OpenMode mode)
{
#if !defined(Q_OS_LINUX)
    Q_UNUSED(url)
    Q_UNUSED(mode)
    return failNow(KIO::ERR_UNSUPPORTED_ACTION, url.toDisplayString());
#else
    QString path;
    if (!urlToLocalPath(url, path)) {
        return KIO::WorkerResult::pass();
    }
    struct stat buff {};
    if (::stat(QFile::encodeName(path).constData(), &buff) != 0) {
        return failNow(errno == EACCES ? KIO::ERR_ACCESS_DENIED : KIO::ERR_DOES_NOT_EXIST, path);
    }
    if (S_ISDIR(buff.st_mode)) {
        return failNow(KIO::ERR_IS_DIRECTORY, path);
    }
    if (!S_ISREG(buff.st_mode)) {
        return failNow(KIO::ERR_CANNOT_OPEN_FOR_READING, path);
    }
    closeFile();
    m_file = new QFile(path);
    if (!m_file->open(mode)) {
        closeFile();
        return failNow(mode & QIODevice::ReadOnly ? KIO::ERR_CANNOT_OPEN_FOR_READING : KIO::ERR_CANNOT_OPEN_FOR_WRITING, path);
    }
    if (mode & QIODevice::ReadOnly) {
        const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
        mimeType(mime.isEmpty() ? QStringLiteral("application/octet-stream") : mime);
    }
    totalSize(static_cast<quint64>(buff.st_size));
    position(0);
    return KIO::WorkerResult::pass();
#endif
}

KIO::WorkerResult ProtonViewFileWorker::read(KIO::filesize_t size)
{
    if (!m_file || !m_file->isOpen()) {
        return failNow(KIO::ERR_CANNOT_OPEN_FOR_READING, QString());
    }
    QByteArray buffer(static_cast<int>(size), Qt::Uninitialized);
    const qint64 n = m_file->read(buffer.data(), static_cast<qint64>(size));
    if (n < 0) {
        const QString name = m_file->fileName();
        closeFile();
        return failNow(KIO::ERR_CANNOT_READ, name);
    }
    buffer.resize(static_cast<int>(n));
    data(buffer);
    return KIO::WorkerResult::pass();
}

KIO::WorkerResult ProtonViewFileWorker::write(const QByteArray &data_)
{
    if (!m_file || !m_file->isWritable()) {
        return failNow(KIO::ERR_CANNOT_OPEN_FOR_WRITING, QString());
    }
    const qint64 n = m_file->write(data_);
    if (n < 0) {
        const int code = m_file->error() == QFileDevice::ResourceError ? KIO::ERR_DISK_FULL : KIO::ERR_CANNOT_WRITE;
        const QString name = m_file->fileName();
        closeFile();
        return failNow(code, name);
    }
    m_file->flush();
    written(static_cast<KIO::filesize_t>(n));
    return KIO::WorkerResult::pass();
}

KIO::WorkerResult ProtonViewFileWorker::seek(KIO::filesize_t offset)
{
    if (!m_file || !m_file->isOpen()) {
        return failNow(KIO::ERR_CANNOT_SEEK, QString());
    }
    if (!m_file->seek(static_cast<qint64>(offset))) {
        const QString name = m_file->fileName();
        closeFile();
        return failNow(KIO::ERR_CANNOT_SEEK, name);
    }
    position(offset);
    return KIO::WorkerResult::pass();
}

KIO::WorkerResult ProtonViewFileWorker::truncate(KIO::filesize_t size)
{
    if (!m_file || !m_file->isOpen()) {
        return failNow(KIO::ERR_CANNOT_TRUNCATE, QString());
    }
    if (!m_file->resize(static_cast<qint64>(size))) {
        const QString name = m_file->fileName();
        closeFile();
        return failNow(KIO::ERR_CANNOT_TRUNCATE, name);
    }
    truncated(size);
    return KIO::WorkerResult::pass();
}

KIO::WorkerResult ProtonViewFileWorker::close()
{
    closeFile();
    return KIO::WorkerResult::pass();
}

#include <kio/workerfactory.h>

class ProtonViewFileWorkerFactory : public KIO::WorkerFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.kde.kio.worker.file" FILE "protonviewfile.json")
public:
    std::unique_ptr<KIO::WorkerBase> createWorker(const QByteArray &pool, const QByteArray &app) override
    {
        return std::make_unique<ProtonViewFileWorker>(pool, app);
    }
};

#include "fileworker.moc"
