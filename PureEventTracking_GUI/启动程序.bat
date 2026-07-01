@echo off
chcp 65001 >nul
setlocal

set "EXE=%~dp0build\Release\PureEventTrack_GUI.exe"

if not exist "%EXE%" (
    echo 未找到可执行文件，正在编译...
    call "%~dp0auto_build.bat"
    if errorlevel 1 exit /b 1
)

echo 启动 PureEventTrack_GUI ...
start "" "%EXE%"
