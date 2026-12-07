@echo off
cd /d "%~dp0"
where opencode >nul 2>&1
if not errorlevel 1 (
  opencode
  exit /b
)
if exist "%LOCALAPPDATA%\OpenCode2\node_modules\@opencode\cli\bin\opencode.exe" (
  "%LOCALAPPDATA%\OpenCode2\node_modules\@opencode\cli\bin\opencode.exe"
  exit /b
)
echo OpenCode nao encontrado. Abra o OpenCode manualmente nesta pasta.
pause
