#pragma once

#include <QString>

// KDE'nin "comment" kullanıcı metadata'sı: xattr user.xdg.comment.
// Dolphin Details görünümündeki Comment sütunu bu değeri okur
// (KFileMetaData::UserMetaData). Linux xattr syscall'larının ince sarmalayıcısı.
namespace XattrComment
{
// Değer yoksa veya okunamıyorsa boş QString döner.
QString get(const QString &path);
// Başarılıysa true. Dosya sisteminin xattr desteği yoksa false.
bool set(const QString &path, const QString &value);
// Başarılıysa true (değer zaten yoksa da true).
bool remove(const QString &path);
}
