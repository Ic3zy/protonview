# Teknik Araştırma Raporu: Dolphin Proton Prefix Identifier

## Özet / Karar

Dolphin'de **yeni bir Details-view sütunu eklemek için resmi bir plugin API'si yoktur.**
Buna karşılık, Dolphin'i yamalama­dan ve `file://` KIO worker'ını ele geçirmeden çalışan,
resmi iki genişleme noktası vardır:

1. **`KOverlayIconPlugin` (`kf6/overlayicon`)** — Dolphin'in kendi
   `KFileItemModelRolesUpdater` sınıfının bizzat yüklediği, dosya ikonuna amblem
   (overlay) eklemek için tasarlanmış resmi plugin arayüzü.
2. **Mevcut `comment` rolü** — Dolphin Details görünümündeki hazır "Comment" sütunu
   değerini Baloo/KFileMetaData `UserMetaData`'dan, yani dosyanın
   `user.xdg.comment` **xattr**'ından okur. Bu xattr'a uygulama adını yazmak,
   sütunun kendiliğinden dolması için yeterlidir; indexer çalışması gerekmez.

MVP bu ikisinin katmanlı kombinasyonudur: overlay her `compatdata/<appid>` klasörünü
anında ve senkron I/O olmadan işaretler; isim eşleşmesi asenkron arka planda çözülüp
`comment` xattr'ına senkronlanır, böylece isim Details görünümünde klasör adının
yanında (ayrı sütunda) görünür ve o sütuna göre sıralanabilir.

Ortam (bu geliştirme makinesi): Dolphin 26.08.3, KF6 KIO 6.32.0, Qt 6, KDE Plasma 6,
native Steam (`~/.local/share/Steam`). Dolphin ve KIO/KFileMetaData kaynakları
`invent.kde.org` (`system/dolphin`, `frameworks/kio`, `frameworks/kfilemetadata`,
master dalları) üzerinden incelendi; satır referansları bu sürüme aittir.

## Araştırma soruları

### 1. Dolphin'de özel dosya sütunu sağlayabilen resmi bir API var mı?

**Hayır.**

- Details görünümünün sütunları (`text`, `size`, `modificationtime`, `type`,
  `comment`, `title`, `artist`, …), `KFileItemModel::rolesInfoMap()` içinde
  **sabit kodlanmış bir tablodur** (`src/kitemviews/kfileitemmodel.cpp`). Kullanıcı
  yalnızca bu tablodaki rolleri açıp kapatabilir; tabloya üçüncü taraf rolü ekleyen
  bir plugin yükleme mekanizması yoktur.
- Baloo tabanlı roller de (`comment`, `title`, `tags`, `rating`, …) Dolphin içinde
  sabit `KBalooRolesProvider` singleton'ı ile gelir
  (`src/kitemviews/private/kbaloorolesprovider.{h,cpp}`); bu sınıf plugin arayüzü
  değildir, alt sınıflandırılıp kaydedilemez.
- Dolphin'in gerçekten yüklediği plugin kategorileri: `kf6/overlayicon`,
  `kf6/thumbcreator` (KIO PreviewJob), `kf6/kfileitemaction` (bağlam menüsü
  eylemleri), `kf6/propertiesdialog` (özellikler iletişim kutusu sekmeleri) ve
  `DolphinVcs` (sürüm kontrolü durumları). Bunların hiçbiri yeni liste sütunu
  tanımlamaz.
- Dolayısıyla `Application` adında özel bir sütun ancak **Dolphin fork'u/yaması**
  ile mümkündür. Her Dolphin sürümünde yeniden derlenip bakımı gereken bu yol,
  "en az müdahaleli" ölçütüne aykırıdır ve MVP'de seçilmemiştir. Uzun vadede doğru
  adres, upstream'e "rol plugin API'si" önerisidir (bu raporun sonunda not edilmiştir).

### 2. KIO üzerinden dosya metadata'sı genişletilebilir mi?

Kısmen; ama kritik kısıt: alanı doldurabilecek tek taraf, `listDir`/`stat`'i yapan
**KIO worker**'dır.

- `KIO::UDSEntry` alanları kapalı bir enum'dur (`kio/udsentry.h`):
  `UDS_DISPLAY_NAME`, `UDS_COMMENT`, `UDS_DISPLAY_TYPE`, `UDS_ICON_NAME`,
  `UDS_ICON_OVERLAY_NAMES`, `UDS_EXTRA…` vb. Dolphin'in fiilen tükettiklerinin
  arasında şunlar vardır:
  - `UDS_DISPLAY_NAME` → `KFileItem::text()` (listede görünen ad, sıralama ve
    filtreleme bunu kullanır),
  - `UDS_COMMENT` → `KFileItem::comment()`,
  - `UDS_ICON_OVERLAY_NAMES` → ikon amblemleri.
- Yerel dosyalar için bu alanları üreten worker `kio_file`'dır
  (`src/kioworkers/file/file.json`, protokol `file`). Dolphin, `compatdata`
  listesini de `file://` üzerinden bu worker'dan alır.
- İş seviyesindeki `KIO::MetaData` haritası iş başına (per-job) konfigürasyondur,
  öğe başına (per-item) metadata taşımaz.

Sonuç: Worker'a dokunmadan öğe başına metadata enjekte etmek mümkün değildir.
`ForwardingWorkerBase` ile `file` protokolünü saran bir worker yazmak teknik olarak
mümkündür ancak **reddedilmiştir**: tüm KDE uygulamalarının (dosya iletişim
kutuları dahil) yerel listeleme yolunu global olarak değiştirir, `file` protokolünün
sahibiyle çakışma/öncelik belirsizliği yaratır ve bakımı zor, kırılgan bir
müdahaledir. Spec ayrıca "hacky yöntemlerle gizleme" demektedir.

### 3. Dolphin dosya listesinde klasör adına ek açıklama veya özel ikon göstermek mümkün mü?

**Evet — üç kanal var, ikisi resmi ve kullanışlı:**

a) **Özel ikon amblemi (resmi):** `KOverlayIconPlugin` (`KIOCore/koverlayiconplugin.h`).
   Dolphin'in `KFileItemModelRolesUpdater` kurucusu `kf6/overlayicon` kategorisindeki
   pluginleri yükler, her öğe için `getOverlays(url)` çağırır ve plugin
   `overlaysChanged` bildirimi gönderdiğinde listeyi tazeler. Arayüz sözleşmesi
   açıktır: "called from the main thread and must not block. It is recommended to
   have a cache" — yani asenkron çözümleme + cache tam da bu plugin için öngörülmüş.
   Overlay, Steam klasörüne hiçbir şey yazmadan, yalnızca eşleşen URL'lerde gösterilir.

b) **Metin açıklaması (mevcut rol üzerinden):** Dolphin'in `comment` rolü
   `KBalooRolesProvider::roleValues()` içinde `KFileMetaData::UserMetaData`'dan
   (`userComment()`) okunur; bu da doğrudan `getxattr("user.xdg.comment")` demektir
   (`kfilemetadata/src/xattr_p.h`, `usermetadata.cpp`). Rol tablosunda
   `comment` için `requiresIndexer=false` işaretlidir: View Properties iletişim
   kutusu bu rolü Baloo indexer kapalıyken bile devre dışı bırakmaz
   (`enable` kontrolü yalnızca `requiresIndexer` rollerine uygulanır,
   `src/settings/viewpropertiesdialog.cpp`). Bir başka deyişle Baloo'nun dosyayı
   indexlemesi gerekmez; xattr'ın kendisi kaynaktır. (Dolphin Baloo'suz derlenirse
   rol boş kalır; resmi Arch/KDE paketleri Baloo ile gelir.)

c) **`.directory` dosyası (mevcut ama reddedildi):** `KFileItem`, bir klasördeki
   `.directory` dosyasının `Comment=` değerini `mimeComment()` ("Type" sütunu) ve
   `Icon=` değerini ikon olarak kullanır (`kio/src/core/kfileitem.cpp`).
   Ancak bu, her prefix klasörünün içine dosya yazmak demektir — Steam verisini
   kirletir, Steam/Proton'un oraya ne yazdığını bilmediğimiz kök dizininde sürpriz
   dosya bırakır, kaldırılması da iz bırakır. Spec'in "Steam'in dosyalarını
   değiştirme" kuralına en aykırı seçenektir; kullanılmamıştır.

### 4. Hangi yaklaşım Dolphin'in mevcut mimarisiyle en uyumlu?

**a + b katmanlı yaklaşım** (yukarıdaki 3a ve 3b):

| Gereksinim | Karşılama biçimi | Kaynak |
|---|---|---|
| Klasör hangi prefix, bir bakışta belli olsun | `KOverlayIconPlugin` amblemi (atom/proton ikonu), URL biçimi eşleştiğinde | Resmi KIO plugin API |
| Uygulama adı klasör adının yanında görünsün | Details görünümünde hazır **Comment** sütunu; değer = `user.xdg.comment` xattr | Dolphin'in mevcut rolü |
| Ek sütun (`Application`) | Resmi API yok (bkz. Soru 1); mevcut Comment sütunu yeniden kullanılır, Dolphin yaması gerekmez | — |
| İsimle sıralama | Comment sütun başlığına tıklamak Dolphin'de o role göre sıralar (generic string role sıralaması modelde mevcut) | `kfileitemmodel.cpp` |
| İsimle arama | **Kısmi:** Dolphin'in filtre çubuğu `text()` (görünen ad = AppID) üzerinde çalışır; uygulama adını aramaz. Baloo araması xattr comment'i kapsamayabilir. Bu, worker müdahalesi olmadan aşılamaz; sınır dokümante edilmiştir | — |
| Normal dosya/klasör davranışı etkilenmesin | Plugin yalnızca `.../steamapps/compatdata/<rakam>` URL'lerinde devreye girer; diğer her şeyde ilk string kontrolünde `return {}` | — |
| Steam dosyaları değişmesin | Dosya adı/içeriği değişmez. Yazılan tek şey dizin inode'undaki `user.xdg.comment` xattr'ıdır; bu, Dolphin'in kendisinin Comments düzenleyicisinin de yazdığı standart KDE kullanıcı metadata'sıdır. `PROTONVIEW_NO_XATTR=1` ile tamamen kapatılabilir, `--clear-comments` ile geri alınabilir | — |

### Karşılaştırılan alternatifler

| Yaklaşım | Sonuç |
|---|---|
| Dolphin fork + yeni rol | Tek "gerçek Application sütunu" yolu; her sürümde bakım, dağıtım karmaşası. MVP dışı, upstream önerisi olarak not edildi |
| `file` KIO worker forwarding hijack'i (`UDS_DISPLAY_NAME`) | İsim + filtrede arama + isme göre doğal sıralama verirdi; ancak tüm KDE'yi etkileyen global, kırılgan müdahale. Reddedildi |
| `.directory` dosyası yazmak | Type sütunu ve ikon değişirdi; prefix köküne yabancı dosya. Reddedildi |
| Baloo extractor plugin'i (`kf6/filemetadata`) | Baloo dizinleri varsayılan olarak indexlemez ve extractor süreci bu iş için aşırı ağır; UserMetaData yolu indexer'sız ve doğrudan çalışıyor |
| Yalnızca overlay plugin | İsim bilgisi listede görünmez, gereksinim 2 karşılanmaz |
| Yalnızca servis menüsü / bağımsız GUI | Spec gereği tek başına çözüm değil; ayrıca plugin otomatik senkron yaptığı için servis menüsü MVP'de gereksiz bulundu |
| **Overlay plugin + comment xattr senkronu (seçilen)** | **Resmi API'lerle, yamasız, işçisiz, geri alınabilir** |

## Steam tarafı

- Kütüphane keşfi: `~/.local/share/Steam/steamapps/libraryfolders.vdf`
  içindeki `path` değerleri (+ kökün kendisi); aday kökler
  `~/.local/share/Steam` ve `~/.steam/steam` (symlink ise kanonik yolla tekilleştirilir).
  Test ve taşınabilirlik için `PROTONVIEW_STEAM_ROOTS` (":" ile ayrılmış) override'ı desteklenir.
- İsim kaynakları (öncelik sırası):
  1. `<kütüphane>/steamapps/appmanifest_<appid>.acf` → `AppState/name`
  2. `<kök>/userdata/<kullanıcı>/config/shortcuts.vdf` (ikili KV) →
     `appid` (uint32 olarak yorumlanır; non-Steam kısayol AppID'leri bu biçimde
     `compatdata` klasör-adıyla birebir eşleşir) + `AppName`
  Uygulanmamış kaynak: `appcache/appinfo.vdf` — biçimi (string-table'lı ikili KV)
  kırılgan ayrıştırma gerektirir; kaldırılmış oyunların ardında kalan prefix'lerin
  adını çözerdi. MVP bilinçli olarak bunu içermez; bilinmeyen AppID yalnızca
  overlay alır, uydurma isim üretilmez. (`appinfo.vdf` desteği ileride ayrı bir
  ayrıştırıcıyla eklenebilir.)
- Yerel doğrulama: bu makinedeki 25 `compatdata` girdisinin 19'u yukarıdaki iki
  kaynakla çözüldü (kurulu Steam oyunları + non-Steam kısayolları); kalanlar
  (ör. `0` ve silinmiş kısayollara ait klasörler) için yalnızca overlay gösterildi.

## Performans tasarımı

- `getOverlays()`: yalnızca URL yolu üzerinde string kontrolleri (scheme, `/steamapps/compatdata/`
  alt dizgisi, dosya adının tamamının rakam olması). Senkron I/O yok, önceden
  çözülmüş cache'e bile bakmadan amblem döner.
- İsim eşleme (acf/vdf ayrıştırması) ilk eşleşen URL'de **bir kez** arka plan
  thread'inde çalışır; sonuç process-geneli cache'te tutulur. `QFileSystemWatcher`
  (libraryfolders.vdf, steamapps dizinleri, userdata config dizinleri) + 180 sn TTL
  ile tazelenir; her liste yenilemede baştan tarama yapılmaz.
- xattr senkronu da arka planda yapılır ve denenen yollar process boyu hatırlanır;
  aynı değere ikinci `setxattr` çağrılmaz.

## Kurulum/keşif gerçeği (uygulamada doğrulandı)

`KPluginMetaData::findPlugins()`, plugin kategorisini yalnızca
`QCoreApplication::libraryPaths()` altındaki dizinlerde arar
(KCoreAddons `kpluginmetadata.cpp`, `forEachPlugin`). Sistem Dolphin'inin
`libraryPaths()`'i `~/.local/...` içermediğinden, kullanıcı önekiyle kurulan
plugin ancak `QT_PLUGIN_PATH` oturum ortamında tanımlıysa bulunur; sistem
kurulumu (`/usr/lib/qt6/plugins/kf6/overlayicon`) doğrudan çalışır. Ayrıca
`KDE_INSTALL_PLUGINDIR`, önek Qt önekinden farklıyken `lib/plugins`
hesaplar — bu yol hiçbir Qt aramasına girmez; CMake bu yüzden hedefi bilinçli
olarak `<libdir>/qt6/plugins`'e sabitler. İki bulgu da gerçek kurulumda
harness + Dolphin üzerinde doğrulandı (README'deki kurulum adımları bu
yüzden `plasma-workspace/env` betiğini içerir).

## Uygulama sonrası düzeltme ve worker kararı

İki bulgu ilk tasarımı değiştirdi:

1. **Baloo düzeltmesi:** `comment` rolünün *değerleri*, `KFileItemModelRolesUpdater`
   yalnızca `Baloo::IndexerConfig::fileIndexingEnabled()` true ise çözer
   (`setRoles` içindeki FileMonitor kapısı). Yani sütun indexer kapalıyken de
   seçilebilir ama **değerler boş kalır**; bu projede Baloo bilinçli olarak
   kapalı tutuldu (kullanıcı tercihi: indeksleme yükü istenmiyor).
2. **Display-name worker'ı (kullanıcı tercihiyle uygulandı):** Listedeki adın
   kendisi (`KFileItem::text()`) yalnızca worker'ın `UDS_DISPLAY_NAME` alanından
   gelir; `.directory` `Name=` bile listede okunmaz. Aynı-protokol
   `ForwardingWorkerBase` sonsuz özyinelemeye girdiği için (scheduler her
   `file` işine aynı plugin'i atar) temiz bir forwarding yolu yoktur. Bu yüzden
   `file` protokolünün sahibi olan, yerel FS üzerinde sadık bir worker
   yazıldı; yalnızca `.../steamapps/compatdata/<appid>` girdilerinde
   `UDS_DISPLAY_NAME = "(Uygulama) AppID"` yazar. Bedelleri: `QT_PLUGIN_PATH`
   etkin olduğu sürece oturumdaki KDE uygulamalarının file worker'ı olur,
   ACL alanları verilmez. `.so` silinince protokol gerçek `kio_file`'a döner.
   `.directory` Comment yolu (Tür sütunu) CLI'da opt-in alternatif olarak kaldı.

## Bilinen sınırlılıklar (özet)

1. Bağımsız bir "Application" sütunu Dolphin'de tanımlanamıyor; isim hazır
   **Comment** sütununda görünür (kullanıcı sütunu bir kez etkinleştirir).
2. Dolphin filtre çubuğu uygulama adına göre filtrelemez (AppID'ye filtreler).
   İsimle sıralama Comment sütunu üzerinden mümkündür.
3. İsmi hiçbir yerel metadata'da bulunamayan prefix'ler yalnızca amblem alır.
4. xattr senkronu, xattr desteklemeyen dosya sistemlerinde (ör. bazı NTFS
   mount'ları) sessizce başarısız olur; overlay yine çalışır.
5. Yalnızca native Steam; Flatpak Steam (`~/.var/app/...`) MVP kapsamı dışıdır
   (kök override ile deneysel olarak eklenebilir).
