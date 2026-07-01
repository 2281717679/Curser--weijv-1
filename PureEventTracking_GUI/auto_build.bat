@echo off
chcp 65001 >nul
setlocal

set "ROOT=%~dp0"
set "BUILD=%ROOT%build"
set "CMAKE=F:\RuanJian\Visual Studio\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

if not exist "%CMAKE%" (
    where cmake >nul 2>&1
    if errorlevel 1 (
        echo 找不到 CMake，请安装 Visual Studio 2022 CMake 组件
        exit /b 1
    )
    set "CMAKE=cmake"
)

if not exist "%BUILD%" mkdir "%BUILD%"

echo === 配置 PureEventTracking_GUI ===
"%CMAKE%" -S "%ROOT%" -B "%BUILD%" -G "Visual Studio 17 2022" -A x64
if errorlevel 1 exit /b 1

echo === 编译 Release ===
"%CMAKE%" --build "%BUILD%" --config Release
if errorlevel 1 exit /b 1

echo.
echo 完成: %BUILD%\Release\PureEventTrack_GUI.exe
pause
