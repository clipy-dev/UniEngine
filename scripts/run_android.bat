@echo off
REM 安裝到已連接的手機並啟動，同時顯示引擎 log
cd /d "%~dp0..\android"
adb install -r app\build\outputs\apk\debug\app-debug.apk || exit /b 1
adb shell am start -n dev.clipy.uniengine.sample/android.app.NativeActivity
adb logcat -s UniEngine
