@echo off
chcp 65001 >nul
echo ===========================================
echo    CMaxTracker CSV Motion Analyzer
echo ===========================================
echo.

REM Check Python installation
python --version >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Python not found
    echo Please install Python 3.8 or higher
    echo Download: https://www.python.org/downloads/
    pause
    exit /b 1
)

echo [INFO] Python version:
python --version
echo.

REM Check and install dependencies
echo [INFO] Checking dependencies...

python -c "import pandas" >nul 2>&1
if errorlevel 1 (
    echo [INFO] Installing pandas...
    pip install pandas -i https://pypi.tuna.tsinghua.edu.cn/simple
)

python -c "import numpy" >nul 2>&1
if errorlevel 1 (
    echo [INFO] Installing numpy...
    pip install numpy -i https://pypi.tuna.tsinghua.edu.cn/simple
)

python -c "import matplotlib" >nul 2>&1
if errorlevel 1 (
    echo [INFO] Installing matplotlib...
    pip install matplotlib -i https://pypi.tuna.tsinghua.edu.cn/simple
)

python -c "import openpyxl" >nul 2>&1
if errorlevel 1 (
    echo [INFO] Installing openpyxl for Excel export...
    pip install openpyxl -i https://pypi.tuna.tsinghua.edu.cn/simple
)

echo.
echo [INFO] Starting program...
echo ===========================================
python motion_analyzer.py

if errorlevel 1 (
    echo.
    echo [ERROR] Program failed to start
    pause
)
