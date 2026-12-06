@echo off
rem Vice Andreas - gera os extras a partir do seu GTA San Andreas (precisa do Python 3).
cd /d "%~dp0"
set VA_PAUSA=1
where py >nul 2>nul
if not errorlevel 1 (
  py -3 gerar_extras.py %*
  goto :eof
)
where python >nul 2>nul
if not errorlevel 1 (
  python gerar_extras.py %*
  goto :eof
)
echo Python nao encontrado. Instale o Python 3 em https://www.python.org/downloads/
echo e marque "Add python.exe to PATH" durante a instalacao. Depois rode este arquivo de novo.
pause