@echo off
rem Abre o DUKE3D.EXE no DOSBox. Instale o DOSBox antes (veja o LEIAME.txt).
cd /d "%~dp0"
set DB=
for %%p in ("%ProgramFiles(x86)%\DOSBox-0.74-3\DOSBox.exe" "%ProgramFiles%\DOSBox-0.74-3\DOSBox.exe" "%ProgramFiles%\DOSBox Staging\dosbox.exe" "%LOCALAPPDATA%\Programs\DOSBox Staging\dosbox.exe") do if exist %%p set DB=%%p
if not defined DB (where dosbox >nul 2>nul && set DB=dosbox)
if not defined DB (
  echo DOSBox nao encontrado. Instale em https://www.dosbox.com ou https://www.dosbox-staging.org
  pause
  exit /b 1
)
if not exist DUKE3D.GRP (
  echo Copie o DUKE3D.GRP do seu jogo para esta pasta antes de jogar.
  pause
  exit /b 1
)
%DB% -conf dosbox-duke3d.conf -noconsole
