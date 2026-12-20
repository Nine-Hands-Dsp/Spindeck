@echo off
rem Compilation de Spindeck (VST3) sous Windows - NINE HANDS | DSP
rem Il faut Visual Studio 2022 (ou plus recent) avec "Developpement Desktop en C++" (CMake est inclus).
rem   build_windows.bat           -> dist\Spindeck.vst3
rem   build_windows.bat install   -> installe aussi dans C:\Program Files\Common Files\VST3 (en administrateur)
setlocal
chcp 65001 >nul
cd /d "%~dp0"

set "CMAKE=cmake"
where cmake >nul 2>nul
if errorlevel 1 (
  set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
  if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -find Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`) do set "CMAKE=%%i"
  )
)
"%CMAKE%" --version >nul 2>nul
if errorlevel 1 (
  echo.
  echo CMake est introuvable. Installe Visual Studio 2022 Community avec la charge de travail
  echo "Developpement Desktop en C++" ^(CMake est inclus^), puis relance ce fichier.
  pause
  exit /b 1
)

echo.
echo === Configuration (la premiere fois, telechargement de JUCE : une a deux minutes) ===
"%CMAKE%" -S . -B build -A x64
if errorlevel 1 goto :fail

echo.
echo === Compilation (5 a 15 minutes la premiere fois) ===
"%CMAKE%" --build build --config Release --parallel
if errorlevel 1 goto :fail

set "OUT=%~dp0build\Spindeck_artefacts\Release\VST3\Spindeck.vst3"
if exist "%~dp0dist\Spindeck.vst3" rmdir /S /Q "%~dp0dist\Spindeck.vst3"
xcopy /E /I /Y /Q "%OUT%" "%~dp0dist\Spindeck.vst3" >nul
rem application autonome (sans Reaper)
set "EXE=%~dp0build\Spindeck_artefacts\Release\Standalone\Spindeck.exe"
if exist "%EXE%" copy /Y "%EXE%" "%~dp0dist\Spindeck.exe" >nul
echo.
echo Compilation terminee : "%~dp0dist\Spindeck.vst3"
if exist "%~dp0dist\Spindeck.exe" echo Application autonome  : "%~dp0dist\Spindeck.exe"

if /I not "%~1"=="install" goto :done
echo.
echo === Installation dans C:\Program Files\Common Files\VST3 ===
xcopy /E /I /Y /Q "%OUT%" "%CommonProgramFiles%\VST3\Spindeck.vst3" >nul 2>nul
if errorlevel 1 (
  echo Copie impossible sans les droits administrateur.
  echo Relance avec clic droit ^> "Executer en tant qu'administrateur",
  echo ou copie toi-meme dist\Spindeck.vst3 dans C:\Program Files\Common Files\VST3
) else (
  echo Spindeck.vst3 installe. Ferme REAPER avant de compiler, puis rouvre-le.
)

:done
pause
exit /b 0

:fail
echo.
echo La compilation a echoue : envoie-moi une capture des dernieres lignes ci-dessus.
pause
exit /b 1
