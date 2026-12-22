@echo off
rem Chay chuong trinh truc tiep bang Python, khong can file .exe
cd /d "%~dp0"
python --version >nul 2>&1 || (echo Chua cai Python. Tai tai python.org va tick "Add Python to PATH". & pause & exit /b)
python -m pip install -q psutil pyserial
python hud_monitor.py
pause
