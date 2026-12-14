cmake_minimum_required(VERSION 3.16)
project(protonview VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
# kcoreaddons_add_plugin, BUILD_SHARED_LIBS kapalıysa plugin'i static yapıp
# hiç kurmaz; istediğimiz MODULE (paylaşılan) plugin.
set(BUILD_SHARED_LIBS ON)

find_package(ECM REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ECM_KDE_MODULE_DIR})
find_package(Qt6 REQUIRED COMPONENTS Core Gui Test)
find_package(KF6CoreAddons REQUIRED)
find_package(KF6KIO REQUIRED)

include(KDEInstallDirs)

# kcoreaddons_add_plugin bunu ister; KDECMakeSettings'in yan etkilerini almadan kendimiz set ediyoruz.
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# Çekirdek: Steam ayrıştırması + xattr. Plugin, CLI ve testler bunu paylaşır;
# arada ekstra katman yoktur.
add_library(protonview_core STATIC
    src/steamapps.cpp
    src/xattrcomment.cpp
)
target_include_directories(protonview_core PUBLIC src)
target_link_libraries(protonview_core PUBLIC Qt6::Core KF6::CoreAddons KF6::KIOCore)

# Dolphin'in KFileItemModelRolesUpdater'ı bu kategoriyi yükler.
# KDE_INSTALL_PLUGINDIR, önek Qt önekinden farklıysa "lib/plugins" hesaplıyor;
# oysa KPluginMetaData yalnızca Qt plugin kökünü (<libdir>/qt6/plugins) tarar.
# Tüm büyük dağıtım düzenlerinde (lib, lib64, multiarch) kök budur:
set(KDE_INSTALL_PLUGINDIR "${KDE_INSTALL_LIBDIR}/qt6/plugins")
kcoreaddons_add_plugin(protonview_overlay
    SOURCES src/overlayplugin.cpp
    INSTALL_NAMESPACE "kf6/overlayicon"
)
target_link_libraries(protonview_overlay PRIVATE protonview_core KF6::KIOCore)

# file:// worker'ı: Dolphin'de görünen adı "(Uygulama) AppID" yapmak için
# UDS_DISPLAY_NAME'i yazar. QT_PLUGIN_PATH içinde olduğu sürece file
# protokolünün sahibi budur; .so silinince gerçek kio_file'a dönülür.
kcoreaddons_add_plugin(protonview_fileworker
    SOURCES src/fileworker.cpp
    INSTALL_NAMESPACE "kf6/kio"
)
target_link_libraries(protonview_fileworker PRIVATE protonview_core KF6::KIOCore)

add_executable(protonview src/main.cpp)
target_link_libraries(protonview PRIVATE protonview_core)

install(TARGETS protonview ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES icons/protonview.svg
        DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/status
        RENAME protonview.svg)

enable_testing()
add_executable(protonview_tests tests/steamappstest.cpp src/overlayplugin.cpp)
target_link_libraries(protonview_tests PRIVATE protonview_core Qt6::Test)
add_test(NAME steamapps COMMAND protonview_tests)
