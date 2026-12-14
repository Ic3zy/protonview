#pragma once

#include <KOverlayIconPlugin>
#include <QStringList>
#include <QUrl>

// Dolphin (ve KOverlayIconPlugin destekleyen diğer KDE görünümleri) için
// compatdata/<appid> klasörlerine "protonview" amblemi gösteren plugin.
class ProtonViewOverlayPlugin : public KOverlayIconPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.kde.overlayicon.protonview")
public:
    explicit ProtonViewOverlayPlugin(QObject *parent = nullptr);

    QStringList getOverlays(const QUrl &item) override;
};
