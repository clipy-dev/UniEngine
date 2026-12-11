@echo off
REM 產生 Android apk（需要 Android SDK + NDK + CMake 3.22.1，用 Android Studio 的 SDK Manager 安裝）
cd /d "%~dp0..\android"
call gradlew.bat assembleDebug -PuniGame=sample || exit /b 1
echo.
echo 完成: android\app\build\outputs\apk\debug\app-debug.apk
