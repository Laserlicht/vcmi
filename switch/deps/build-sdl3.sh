#!/usr/bin/env bash
#
# build-sdl3.sh, part of VCMI engine
#
# Authors: listed in file AUTHORS in main folder
#
# License: GNU General Public License v2.0 or later
# Full text of license available in license.txt file, in main folder
#
# Cross-compile SDL3 and its add-ons for Nintendo Switch (devkitA64 + libnx).
# devkitPro only packages SDL2, so SDL3 gets the community Switch backend
# (https://github.com/neomody77/sdl3-switch: video via EGL/GLES2, audio via audout,
# gamepad via hid) applied as a patch. Installs static libs into portlibs/switch.
# Codecs come from the portlibs packages already installed for SDL2 (libpng, libjpeg,
# libwebp, freetype, harfbuzz); everything else uses the add-ons' bundled decoders.
set -euo pipefail

: "${DEVKITPRO:=/opt/devkitpro}"
export PATH="$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH"
PREFIX="$DEVKITPRO/portlibs/switch"
SRCROOT="${SRCROOT:-$HOME/vcmi-switch-deps}"

SDL_VER="${SDL3_VER:-3.4.18}"
IMAGE_VER="${SDL3_IMAGE_VER:-3.4.8}"
MIXER_VER="${SDL3_MIXER_VER:-3.2.4}"
TTF_VER="${SDL3_TTF_VER:-3.2.2}"
PATCH_COMMIT="${SDL3_SWITCH_PATCH_COMMIT:-182e511214d7600e4bdab8606d7caf0ef744afd6}"
PATCH_SHA256="${SDL3_SWITCH_PATCH_SHA256:-}"

mkdir -p "$SRCROOT"; cd "$SRCROOT"

fetch() { # <url> <file>
  [ -f "$2" ] || curl -L --fail --retry 3 -o "$2" "$1"
}

# configure + build + install one CMake project with the Switch toolchain
build() { # <srcdir> [cmake args...]
  local src="$1"; shift
  rm -rf "$src/build-switch"
  cmake -S "$src" -B "$src/build-switch" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DBUILD_SHARED_LIBS=OFF \
    "$@"
  cmake --build "$src/build-switch" -j"$(nproc)"
  cmake --install "$src/build-switch"
}

echo "############ SDL3 $SDL_VER (+ Switch backend) ############"
fetch "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL3-$SDL_VER.tar.gz" "SDL3-$SDL_VER.tar.gz"
fetch "https://raw.githubusercontent.com/neomody77/sdl3-switch/$PATCH_COMMIT/sdl3-switch.patch" "sdl3-switch-$PATCH_COMMIT.patch"
if [ -n "$PATCH_SHA256" ]; then
  echo "$PATCH_SHA256  sdl3-switch-$PATCH_COMMIT.patch" | sha256sum -c -
fi
rm -rf "SDL3-$SDL_VER"
tar xzf "SDL3-$SDL_VER.tar.gz"
# the patch is rooted at external/SDL3/ of its home repo
patch -d "SDL3-$SDL_VER" -p3 < "sdl3-switch-$PATCH_COMMIT.patch"
build "SDL3-$SDL_VER" \
  -DSDL_SHARED=OFF -DSDL_STATIC=ON \
  -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL_TESTS=OFF

echo "############ SDL3_image $IMAGE_VER ############"
fetch "https://github.com/libsdl-org/SDL_image/releases/download/release-$IMAGE_VER/SDL3_image-$IMAGE_VER.tar.gz" "SDL3_image-$IMAGE_VER.tar.gz"
rm -rf "SDL3_image-$IMAGE_VER"
tar xzf "SDL3_image-$IMAGE_VER.tar.gz"
build "SDL3_image-$IMAGE_VER" \
  -DSDLIMAGE_VENDORED=OFF -DSDLIMAGE_DEPS_SHARED=OFF -DSDLIMAGE_SAMPLES=OFF \
  -DSDLIMAGE_AVIF=OFF -DSDLIMAGE_JXL=OFF -DSDLIMAGE_TIF=OFF -DSDLIMAGE_SVG=OFF

echo "############ SDL3_mixer $MIXER_VER ############"
fetch "https://github.com/libsdl-org/SDL_mixer/releases/download/release-$MIXER_VER/SDL3_mixer-$MIXER_VER.tar.gz" "SDL3_mixer-$MIXER_VER.tar.gz"
rm -rf "SDL3_mixer-$MIXER_VER"
tar xzf "SDL3_mixer-$MIXER_VER.tar.gz"
build "SDL3_mixer-$MIXER_VER" \
  -DSDLMIXER_VENDORED=OFF -DSDLMIXER_DEPS_SHARED=OFF -DSDLMIXER_EXAMPLES=OFF -DSDLMIXER_TESTS=OFF \
  -DSDLMIXER_FLAC_LIBFLAC=OFF -DSDLMIXER_MP3_MPG123=OFF \
  -DSDLMIXER_VORBIS_VORBISFILE=OFF -DSDLMIXER_VORBIS_TREMOR=OFF \
  -DSDLMIXER_OPUS=OFF -DSDLMIXER_MIDI=OFF -DSDLMIXER_MOD=OFF \
  -DSDLMIXER_GME=OFF -DSDLMIXER_WAVPACK=OFF

echo "############ SDL3_ttf $TTF_VER ############"
fetch "https://github.com/libsdl-org/SDL_ttf/releases/download/release-$TTF_VER/SDL3_ttf-$TTF_VER.tar.gz" "SDL3_ttf-$TTF_VER.tar.gz"
rm -rf "SDL3_ttf-$TTF_VER"
tar xzf "SDL3_ttf-$TTF_VER.tar.gz"
build "SDL3_ttf-$TTF_VER" \
  -DSDLTTF_VENDORED=OFF -DSDLTTF_SAMPLES=OFF -DSDLTTF_PLUTOSVG=OFF

echo "SDL3 DONE: $(ls "$PREFIX"/lib/libSDL3*.a | tr '\n' ' ')"
