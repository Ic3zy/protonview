# ProtonView — Dolphin Proton Prefix Identifier

[English](README.md) | **Türkçe**

Steam Proton `compatdata` klasörlerinin hangi uygulamaya ait olduğunu Dolphin
içinde gösterir. Klasör adları/AppID'ler asla değiştirilmez, Steam dosyalarına
dokunulmaz (bkz. alttaki "xattr notu").

```
steamapps/compatdata/
├── 227300        → Euro Truck Simulator 2
├── 3665324850    → YandereSimulator.exe
└── 4242424242    → (bilinmiyor — yalnızca amblem)
```

![Dolphin'de compatdata klasörü](docs/screenshot.png)

## Çalışma biçimi

İki bileşen (ayrıntılı gerekçe ve alternatiflerin karşılaştırması:
[`docs/RESEARCH.md`](docs/RESEARCH.md)):

1. **İsim worker'ı** — `file://` protokolünün worker'ı. Dolphin'de görünen ad
   yalnızca KIO worker'ın `UDS_DISPLAY_NAME` alanından gelir; bu worker,
   `.../steamapps/compatdata/<appid>` girdilerinde adı **"(Uygulama Adı) AppID"**
   yapar (örn. `(Euro Truck Simulator 2) 227300`). İsme göre sıralama ve filtre
   çubuğu bu görünen ad üzerinde çalışır. Gerçek klasör adı/AppID değişmez;
   worker diğer tüm `file://` işlemlerini (stat/listDir/get/put/copy/del/…)
   yerel FS'de uygular.
2. **İkon amblemi** — `KOverlayIconPlugin` (`kf6/overlayicon`). Aynı klasörlere
   atom/proton amblemi ekler. Disk yazılmaz.

> **Önemli:** Worker, `QT_PLUGIN_PATH` bu plugin'i içerdiği sürece oturumdaki
> KDE uygulamalarının `file://` worker'ı olur. Kaldırma = `.so`'yu silmek
> (+ ortam betiğini kaldırmak); protokol gerçek `kio_file`'a döner.
> Bilinen fark: ACL alanları verilmez (Özellikler ACL sekmesi boş kalır).
>
> **xattr notu:** Worker ayrıca `user.xdg.comment` xattr'ını da senkronlar
> (Dolphin Comment sütunu için; bu sütunun değerleri Baloo indekslemesi
> kapalıyken çözülmez). İstemiyorsanız `PROTONVIEW_NO_XATTR=1` ile kapatın.

> **Baloo'suz alternatif:** Ekran görüntüsündeki gibi isim görmek için Baloo
> gerekmiyor (worker yolu). Baloo açıkken Comment sütunu da dolar; kapalıyken
> sütun boş kalır, isim zaten Ad sütunundadır.

## Gereksinimler

- Linux, KDE Plasma 6, Dolphin, KDE Frameworks 6, Qt 6
- Native Steam (`~/.local/share/Steam` veya `~/.steam/steam`)
- Derleme: CMake, Ninja/Make, ECM (`extra-cmake-modules`), KF6 KIO/CoreAddons dev

## Kurulum

Kullanıcı kurulumu (root gerekmez):

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$HOME/.local" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build
cmake --install build
```

Kurulan dosyalar (önek `$HOME/.local` ise):

- `lib/qt6/plugins/kf6/overlayicon/libprotonview_overlay.so`
- `lib/qt6/plugins/kf6/kio/libprotonview_fileworker.so` (file worker)
- `bin/protonview` (CLI)
- `share/icons/hicolor/scalable/status/protonview.svg`

**Önemli (kullanıcı kurulumu):** KPluginMetaData yalnızca Qt'nin
`libraryPaths()`'ini tarar; sistem Dolphin'i varsayılan olarak
`~/.local/lib/qt6/plugins`'i *göremez*. Dolphin'in plugin'i bulması için
`QT_PLUGIN_PATH`'in oturum ortamında tanımlı olması gerekir. Plasma'da
kalıcı yol, bir oturum betiği eklemektir:

```bash
mkdir -p ~/.config/plasma-workspace/env
cat > ~/.config/plasma-workspace/env/protonview.sh <<'EOF'
#!/bin/sh
QT_PLUGIN_PATH="$HOME/.local/lib/qt6/plugins${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
export QT_PLUGIN_PATH
EOF
chmod +x ~/.config/plasma-workspace/env/protonview.sh
```

Sonra **oturumu kapatıp açın** (veya Dolphin'i şimdilik elle başlatın:
`QT_PLUGIN_PATH="$HOME/.local/lib/qt6/plugins" dolphin`).

## İndirilebilir sürüm (GitHub Releases)

Kaynaktan derlemek istemiyorsan [Releases](https://github.com/Ic3zy/protonview/releases)
sayfasındaki `protonview-vX.Y.Z-linux-x86_64.tar.xz` dosyasını indir
(doğrula: `sha256sum -c *.sha256`):

```bash
mkdir -p /tmp/protonview-release
tar -xJf protonview-v*-linux-x86_64.tar.xz -C /tmp/protonview-release --strip-components=1
cp -r /tmp/protonview-release/lib/* ~/.local/lib/
cp /tmp/protonview-release/bin/protonview ~/.local/bin/
cp -r /tmp/protonview-release/share/icons/hicolor/* ~/.local/share/icons/hicolor/
# ardından yukarıdaki QT_PLUGIN_PATH oturum betiğini ekleyip oturumu yenile
```

Tarball kökü `lib/`, `bin/`, `share/` düzenindedir; sistem kurulumunda aynı
içeriği `/usr` altına kopyalayabilirsin (ancak worker önceliği için kullanıcı
kurulumu + betik yolu önerilir, bkz. RESEARCH.md).

## Kullanım

1. Dolphin'de bir kütüphanenin `steamapps/compatdata` klasörüne gidin —
   her prefix klasörü `(Uygulama Adı) AppID` biçiminde ve atom amblemli görünür.
2. Görünüm bağımsızdır: Icons görünümünde de Details'te de isim klasör adının
   kendisindedir. İsme göre sıralama Ad sütunundan yapılır.

CLI (eşleme doğrulama / elle senkron / kaldırma temizliği):

```bash
protonview                   # AppID -> uygulama adı listesi
protonview --sync-comments   # xattr'ları hemen senkronla
protonview --clear-comments  # yazılan xattr'ları sök (kaldırmadan önce)
protonview --sync-directory  # Baloo'suz alternatif: ".directory" Comment yazar (Tür sütunu, opt-in)
protonview --clear-directory # yazılan ".directory" dosyalarını söker
```

Ortam değişkenleri:

- `PROTONVIEW_STEAM_ROOTS` — ":" ile ayrılmış Steam kök yolları (varsayılan keşfi geçersiz kılar)
- `PROTONVIEW_NO_XATTR=1` — plugin xattr yazmaz (yalnızca amblem)

## Kaldırma

```bash
protonview --clear-comments        # xattr temizliği
protonview --clear-directory       # .directory temizliği (kullandıysan)
rm -f ~/.config/plasma-workspace/env/protonview.sh   # QT_PLUGIN_PATH betiği
xargs -r rm < build/install_manifest.txt             # plugin + worker + CLI + ikon
gtk-update-icon-cache ~/.local/share/icons/hicolor 2>/dev/null || true
```

Sonra oturumu kapatıp açın (veya Dolphin/uygulamaları yeniden başlatın);
`file://` protokolü gerçek `kio_file` worker'ına döner.

## Bilinen sınırlılıklar

- İsim, Ad sütununda `(Uygulama) AppID` biçiminde görünür; bağımsız bir
  `Application` sütunu Dolphin'de plugin API'siyle tanımlanamıyor.
- Worker, `QT_PLUGIN_PATH` betiği etkin olduğu sürece oturumdaki KDE
  uygulamaları için `file://` worker'ıdır (bilinçli tercih; kaldırma yukarıda).
  ACL alanları verilmez; FileJob'un temel işlemleri (open/read/write/seek/
  truncate) desteklenir.
- İsmi hiçbir yerel metadata'da bulunamayan prefix'ler (silinmiş oyun/kısayol)
  yalnızca amblem alır; uydurma isim üretilmez.
- Yalnızca native Steam; Flatpak Steam MVP kapsamı dışındadır.
- Birincil kaynaklar `.acf` ve `shortcuts.vdf`'dir; `appcache/appinfo.vdf`
  ayrıştırması bilinçli olarak kapsam dışı bırakıldı (bkz. RESEARCH.md).

## Lisans

GPL-2.0-or-later
