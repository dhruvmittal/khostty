# Maintainer: Dhruv <dhruv@example.com>
pkgname=khostty
pkgver=0.2.0
pkgrel=1
pkgdesc="A native KDE Plasma 6 terminal emulator powered by libghostty-vt"
arch=('x86_64' 'aarch64')
url="https://github.com/dhruv/khostty"
license=('MIT')
# Note: libghostty-vt is available from upstream Ghostty releases / AUR.
depends=(
    'libghostty-vt'
    'qt6-base'
    'qt6-declarative'
    'qqc2-desktop-style'
    'kconfig'
    'kcolorscheme'
    'kcoreaddons'
    'ki18n'
    'knotifications'
    'kwindowsystem'
    'fontconfig'
    'freetype2'
    'harfbuzz'
)
makedepends=(
    'cmake'
    'ninja'
    'extra-cmake-modules'
    'pkgconf'
    'qt6-shadertools'
)

build() {
    cd "${startdir}"
    cmake -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -DBUILD_TESTING=OFF
    cmake --build build
}

package() {
    cd "${startdir}"
    DESTDIR="${pkgdir}" cmake --install build
}
