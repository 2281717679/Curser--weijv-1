@echo off
chcp 65001 >nul
echo ===========================================
echo    CMaxTracker CSV Quick Analyzer (CLI)
echo ===========================================
echo.
echo Usage: quick_analyze ^<csv_file^> [output_dir] [calib_factor]
echo.
echo Examples:
echo   start_quick.bat ..\reference\test2.csv
echo   start_quick.bat ..\reference\test2.csv .\output
echo   start_quick.bat ..\reference\test2.csv .\output 0.3335
echo.
echo Default calibration: 0.3335 um/px (applies to both X and Y)
echo ===========================================
echo.

REM Check Python
python --version >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Python not found
    pause
    exit /b 1
)

REM Check dependencies
python -c "import pandas, numpy, matplotlib" >nul 2>&1
if errorlevel 1 (
    echo [INFO] Installing dependencies...
    pip install pandas numpy matplotlib openpyxl -i https://pypi.tuna.tsinghua.edu.cn/simple
)

REM Run analysis
if "%~1"=="" (
    echo [ERROR] Please provide CSV file path
    echo.
    echo Drag and drop a CSV file onto this batch file,
    echo or run with: start_quick.bat ^<csv_file^>
    pause
    exit /b 1
)

python quick_analyze.py %*
pause
