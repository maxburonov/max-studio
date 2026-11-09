@echo off
rem Max Plugin Lab - build on Windows (Visual Studio 2022 + CMake)
setlocal
cd /d "%~dp0"
where cmake >nul 2>nul
if errorlevel 1 (
  if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
    set "PATH=%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"
  ) else (
    echo CMake was not found. Install Visual Studio 2022 with "Desktop development with C++" (it brings CMake^).
    pause
    exit /b 1
  )
)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
if errorlevel 1 goto failed
cmake --build build --config Release --target MaxPluginLab
if errorlevel 1 goto failed
powershell -NoProfile -Command "Compress-Archive -Force -Path 'build\MaxPluginLab_artefacts\Release\Max Plugin Lab.exe','README.md' -DestinationPath 'Max Plugin Lab (Windows).zip'"
echo.
echo Done: build\MaxPluginLab_artefacts\Release\Max Plugin Lab.exe
echo       Max Plugin Lab (Windows).zip
start "" "build\MaxPluginLab_artefacts\Release"
pause
exit /b 0
:failed
echo.
echo The build failed - send the text above to Claude.
pause
exit /b 1
