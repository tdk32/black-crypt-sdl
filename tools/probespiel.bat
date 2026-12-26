@echo off
rem Startet Black Crypt auf einer der 13 Karten mit passend starker Gruppe.
rem Aufruf: Probespiel.bat [Karte]. Gespeichert wird in probespiel\eigene, nicht bei den eigenen Spielstaenden.
rem Die Spielstaende schreibt bc_playthrough --starts, siehe re/notes/durchspielen.md
cd /d "%~dp0"
set "K=%~1"
if defined K goto start
:frage
echo.
echo   Auf den Karten 8, 9 und 10 steht die Gruppe einen Schritt vor dem Eingang:
echo   vorbereiten, dann einen Schritt vorwaerts gehen.
echo.
set "K="
set /p "K=Karte (1 bis 13, leer = Ende): "
if not defined K exit /b
:start
set "N=%K%"
if "%K:~1%"=="" set "N=0%K%"
if not exist "probespiel\karte%N%\CHARACTERSA" (
  echo   Karte "%K%" gibt es nicht.
  goto frage
)
start "" black-crypt.exe --load "probespiel\karte%N%\CHARACTERSA" --saves "probespiel\eigene"
