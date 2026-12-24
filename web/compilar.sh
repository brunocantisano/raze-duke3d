#!/usr/bin/env bash
# Compila o jogo para o navegador e monta o site numa pasta pronta para publicar.
#
#   web/compilar.sh [pasta de trabalho]     (padrão: build-web, na raiz do repositório)
#
# Precisa de Linux com cmake, ninja, python3, curl e um compilador C++. O resto
# é baixado, sempre nas mesmas versões. O site fica em <pasta de trabalho>/site.
# WEB_DEPURAR=ON deixa os nomes das funções no wasm, para achar a causa de erros.
set -euo pipefail

RAIZ=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "${1:-$RAIZ/build-web}"
T=$(cd "${1:-$RAIZ/build-web}" && pwd)
FORA="$T/fora"		# bibliotecas prontas
EH=-fwasm-exceptions	# precisa ser igual em tudo que entra no link
mkdir -p "$T/feito" "$FORA"

baixar() {	# nome, caminho no codeload.github.com, sha256
	[ -d "$T/$1" ] && return
	echo "== Baixando $1"
	curl -sSfL --retry 4 -o "$T/$1.tgz" "https://codeload.github.com/$2"
	echo "$3  $T/$1.tgz" | sha256sum -c --quiet
	rm -rf "$T/$1.tmp"
	mkdir "$T/$1.tmp"
	tar xf "$T/$1.tgz" -C "$T/$1.tmp" --strip-components=1
	mv "$T/$1.tmp" "$T/$1"
	rm "$T/$1.tgz"
}

etapa() {	# nome da função, que só roda uma vez por pasta de trabalho
	[ -e "$T/feito/$1" ] && return
	echo "== $1"
	# Num processo à parte, porque o "set -e" não vale dentro de um "if" ou "||".
	( set -e; "$1" ) > "$T/$1.log" 2>&1 &
	if ! wait $!; then
		tail -n 60 "$T/$1.log"
		echo "Falhou em $1. Registro completo: $T/$1.log"
		exit 1
	fi
	touch "$T/feito/$1"
}

ferramentas() {
	cmake -S "$RAIZ/web/ferramentas" -B "$T/ferramentas" -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build "$T/ferramentas"
}

emscripten() {
	"$T/emsdk/emsdk" install 4.0.23
	"$T/emsdk/emsdk" activate 4.0.23
}

libvpx() {
	mkdir -p "$T/vpx-build"
	cd "$T/vpx-build"
	emconfigure "$T/vpx/configure" --target=generic-gnu --prefix="$FORA" \
		--disable-examples --disable-tools --disable-docs --disable-unit-tests \
		--disable-multithread --disable-vp8-encoder --disable-vp9-encoder \
		--disable-runtime-cpu-detect --disable-webm-io --extra-cflags="-O2 $EH"
	emmake make -j"$(nproc)"
	emmake make install
}

libsndfile() {
	emcmake cmake -S "$T/sndfile" -B "$T/sndfile-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$FORA" -DBUILD_SHARED_LIBS=OFF -DCMAKE_C_FLAGS=$EH \
		-DENABLE_EXTERNAL_LIBS=OFF -DENABLE_MPEG=OFF -DENABLE_CPACK=OFF \
		-DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DBUILD_REGTEST=OFF
	cmake --build "$T/sndfile-build"
	cmake --install "$T/sndfile-build"
}

zmusic() {
	emcmake cmake -S "$T/zmusic-src" -B "$T/zmusic-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$FORA" -DBUILD_SHARED_LIBS=OFF \
		-DCMAKE_C_FLAGS=$EH -DCMAKE_CXX_FLAGS=$EH -DDYN_SNDFILE=OFF -DDYN_MPG123=OFF \
		-DSNDFILE_INCLUDE_DIR="$FORA/include" -DSNDFILE_LIBRARY="$FORA/lib/libsndfile.a" \
		-DCMAKE_FIND_ROOT_PATH="$FORA"
	cmake --build "$T/zmusic-build"
	cmake --install "$T/zmusic-build"
}

baixar emsdk emscripten-core/emsdk/tar.gz/refs/tags/4.0.23 a91a4c1f42dbb0345faac093161e27d43e9b6964840d8c8d80976ab8d3eaf2d3
baixar vpx webmproject/libvpx/tar.gz/refs/tags/v1.14.1 901747254d80a7937c933d03bd7c5d41e8e6c883e0665fadcb172542167c7977
baixar sndfile libsndfile/libsndfile/tar.gz/refs/tags/1.2.2 ffe12ef8add3eaca876f04087734e6e8e029350082f3251f565fa9da55b52121
baixar zmusic-src ZDoom/ZMusic/tar.gz/refs/tags/1.1.14 f04410fe4ea08136f37703e7715c27df4c8532ace1e721cf40c6f303a93acc54

etapa ferramentas
etapa emscripten
# shellcheck disable=SC1091
source "$T/emsdk/emsdk_env.sh" 2> /dev/null
# O fluidsynth do ZMusic pede a glib, que não existe no navegador.
export EM_PKG_CONFIG_PATH="$RAIZ/web/glib-minima" PKG_CONFIG_PATH="$RAIZ/web/glib-minima"
etapa libvpx
etapa libsndfile
etapa zmusic

echo "== Compilando o jogo"
emcmake cmake -S "$RAIZ" -B "$T/raze" -G Ninja -DCMAKE_BUILD_TYPE=Release \
	-DIMPORT_EXECUTABLES="$T/ferramentas/ImportExecutables.cmake" \
	-DCMAKE_FIND_ROOT_PATH="$FORA" -DPK3_QUIET_ZIPDIR=ON \
	-DNO_GTK=ON -DNO_OPENMP=ON -DFORCE_INTERNAL_BZIP2=ON \
	-DZMUSIC_INCLUDE_DIR="$FORA/include" -DZMUSIC_LIBRARIES="$FORA/lib/libzmusic.a" \
	-DVPX_INCLUDE_DIR="$FORA/include" -DVPX_LIBRARIES="$FORA/lib/libvpx.a" \
	-DWEB_SNDFILE="$FORA/lib/libsndfile.a" -DWEB_DEPURAR="${WEB_DEPURAR:-OFF}"
cmake --build "$T/raze"

echo "== Montando o site"
rm -rf "$T/site"
mkdir "$T/site"
cp "$RAIZ"/web/pagina/* "$T/raze/raze.js" "$T/raze/raze.wasm" "$T/raze/raze.pk3" "$RAIZ/soundfont/raze.sf2" "$T/site/"
cp -r "$RAIZ/package/personagens" "$T/site/"
du -sh "$T/site"
