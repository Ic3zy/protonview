#include "xattrcomment.h"

#include <QFile>

#if defined(Q_OS_LINUX)
#include <sys/xattr.h>
#endif

namespace
{
constexpr const char *CommentXattr = "user.xdg.comment";
}

QString XattrComment::get(const QString &path)
{
#if defined(Q_OS_LINUX)
    const QByteArray encoded = QFile::encodeName(path);
    const ssize_t size = getxattr(encoded.constData(), CommentXattr, nullptr, 0);
    if (size <= 0) {
        return {};
    }
    QByteArray buffer(size, Qt::Uninitialized);
    const ssize_t read = getxattr(encoded.constData(), CommentXattr, buffer.data(), size);
    if (read <= 0) {
        return {};
    }
    buffer.resize(read);
    return QString::fromUtf8(buffer);
#else
    Q_UNUSED(path)
    return {};
#endif
}

bool XattrComment::set(const QString &path, const QString &value)
{
#if defined(Q_OS_LINUX)
    const QByteArray encoded = QFile::encodeName(path);
    const QByteArray data = value.toUtf8();
    return setxattr(encoded.constData(), CommentXattr, data.constData(), data.size(), 0) == 0;
#else
    Q_UNUSED(path)
    Q_UNUSED(value)
    return false;
#endif
}

bool XattrComment::remove(const QString &path)
{
#if defined(Q_OS_LINUX)
    const QByteArray encoded = QFile::encodeName(path);
    // Değer yoksa ENODATA döner; bu da hedefin sağlandığı anlamına gelir.
    return removexattr(encoded.constData(), CommentXattr) == 0;
#else
    Q_UNUSED(path)
    return false;
#endif
}
