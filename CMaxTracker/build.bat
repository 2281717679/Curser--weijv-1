@echo off
chcp 65001 >nul
echo ========================================
echo   CMax Tracker - 编译脚本
echo ========================================
echo.

REM 检查 CMake 是否可用
cmake --version >nul 2>&1
if errorlevel 1 (
    echo 错误: 未找到 CMake，请确保 CMake 已安装并添加到 PATH
    exit /b 1
)

REM 创建并进入构建目录
if not exist build mkdir build
cd build

echo [1/3] 正在配置项目...
cmake .. -G "Visual Studio 17 2022" -A x64
if errorlevel 1 (
    echo 错误: CMake 配置失败
    exit /b 1
)

echo.
echo [2/3] 正在编译项目 (Release 模式)...
cmake --build . --config Release
if errorlevel 1 (
    echo 错误: 编译失败
    exit /b 1
)

echo.
echo [3/3] 编译完成！
echo.
echo 可执行文件位置:
echo   - Release\cmax_offline.exe
echo.
echo 使用示例:
echo   Release\cmax_offline.exe "你的数据.raw"
echo.
echo 更多参数:
echo   Release\cmax_offline.exe --help
echo.

pause
