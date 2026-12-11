@echo off
REM 產生 Windows exe（需要 Visual Studio 2022 + CMake）
cd /d "%~dp0.."
cmake --preset win-msvc || exit /b 1
cmake --build --preset win-msvc-release || exit /b 1
echo.
echo 完成: build\win-msvc\games\sample\Release\sample.exe
