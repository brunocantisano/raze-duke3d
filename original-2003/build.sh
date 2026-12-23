#!/bin/sh
# Compila o DUKE3D.EXE (DOS, 32 bits) a partir do código-fonte de 2003
# usando o Open Watcom 2. Defina WATCOM apontando para a instalação.
# Uso: WATCOM=/caminho/do/openwatcom ./build.sh
set -e
: "${WATCOM:?defina WATCOM com a pasta do Open Watcom}"
case "$(uname -m)" in x86_64) BIN="$WATCOM/binl64" ;; *) BIN="$WATCOM/binl" ;; esac
export WATCOM PATH="$BIN:$WATCOM/binw:$PATH" INCLUDE="$WATCOM/h"
cd "$(dirname "$0")/source"
# Mesmas opções do MAKEFILE original de 2003 (/5r /s /otexan -imact)
for f in game actors gamedef global menues player premap sector rts config animlib; do
  wcc386 "$f.c" -bt=dos -5r -s -otexan -imact -q -fo="$f.obj"
done
wcc386 sounds.c -bt=dos -zu -5r -s -otexan -imact -q -fo=sounds.obj
wlink @duke3d.lnk
ls -l duke3d.exe
