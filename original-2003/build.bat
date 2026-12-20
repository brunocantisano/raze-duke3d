@echo off
rem Compila o DUKE3D.EXE no Windows com o Open Watcom 2 (rode no prompt do Open Watcom).
cd /d "%~dp0source"
for %%f in (game actors gamedef global menues player premap sector rts config animlib) do (
  wcc386 %%f.c -bt=dos -5r -s -otexan -imact -q -fo=%%f.obj || goto erro
)
wcc386 sounds.c -bt=dos -zu -5r -s -otexan -imact -q -fo=sounds.obj || goto erro
wlink @duke3d.lnk || goto erro
echo Pronto: source\duke3d.exe
goto :eof
:erro
echo Falhou a compilacao.
exit /b 1
