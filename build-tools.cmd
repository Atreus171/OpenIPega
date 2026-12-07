@echo off
setlocal EnableExtensions

rem Compila as ferramentas de instalacao/remocao (modo usuario).
rem Nao instala nada.

set "ROOT=%~dp0"
set "VC=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"

if not exist "%VC%" (
    echo ERRO: vcvars64.bat nao encontrado.
    exit /b 1
)

call "%VC%" >nul 2>&1
if errorlevel 1 (
    echo ERRO: falha ao inicializar o ambiente do Visual Studio.
    exit /b 1
)

if not exist "%ROOT%tools\out" mkdir "%ROOT%tools\out"

cd /d "%ROOT%"

cl /nologo /W4 /O2 /DUNICODE /D_UNICODE /Fo:"tools\out\\" /Fe:"tools\out\openipega-install.exe" tools\install.c
if errorlevel 1 goto :fail

cl /nologo /W4 /O2 /DUNICODE /D_UNICODE /Fo:"tools\out\\" /Fe:"tools\out\openipega-uninstall.exe" tools\uninstall.c
if errorlevel 1 goto :fail

echo.
echo Ferramentas: tools\out\openipega-install.exe e openipega-uninstall.exe
exit /b 0

:fail
echo.
echo Build das ferramentas falhou.
exit /b 1
