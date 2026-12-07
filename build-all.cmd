@echo off
setlocal EnableExtensions

rem Build completo e reproduzivel (sem instalar nada):
rem   1. testes sinteticos com /W4 /WX
rem   2. driver x64
rem   3. ferramentas de install/uninstall
rem   4. catalogo do pacote (nao assinado)
rem
rem Uso: build-all.cmd

set "ROOT=%~dp0"
set "VC=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
set "INF2CAT=%ROOT%tools\wdk\pkg\c\bin\10.0.26100.0\x86\Inf2Cat.exe"

if not exist "%VC%" (
    echo ERRO: vcvars64.bat nao encontrado.
    exit /b 1
)

echo === [1/4] Testes sinteticos ===
call "%VC%" >nul 2>&1
if errorlevel 1 exit /b 1
pushd "%ROOT%"
cl /nologo /W4 /WX /O2 /TC decoder.c gamepad.c test.c /Fe:test.exe
if errorlevel 1 goto :fail
test.exe
if errorlevel 1 goto :fail
popd

echo === [2/4] Driver x64 ===
call "%ROOT%build-driver.cmd"
if errorlevel 1 goto :fail

echo === [3/4] Ferramentas ===
call "%ROOT%build-tools.cmd"
if errorlevel 1 goto :fail

echo === [4/4] Catalogo ===
if not exist "%INF2CAT%" (
    echo ERRO: Inf2Cat nao encontrado em "%INF2CAT%".
    goto :fail
)
"%INF2CAT%" /driver:"%ROOT%driver\out" /os:10_X64
if errorlevel 1 goto :fail

echo.
echo Build completo concluido.
echo   driver\out\OpenIPega.sys  (nao assinado)
echo   driver\out\OpenIPega.inf
echo   driver\out\openipega.cat  (nao assinado)
echo   tools\out\openipega-install.exe
echo   tools\out\openipega-uninstall.exe
exit /b 0

:fail
echo.
echo Build completo falhou.
exit /b 1
