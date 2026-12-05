@echo off
rem Start the ECG PC host application (desktop window).
cd /d "%~dp0"
if not exist ".venv\Scripts\pythonw.exe" (
  echo Python environment not found. Run:
  echo   E:\Env\miniconda3\python.exe -m venv .venv
  echo   .venv\Scripts\python.exe -m pip install -r pc_host\requirements.txt
  pause
  exit /b 1
)
start "" ".venv\Scripts\pythonw.exe" -m pc_host gui
