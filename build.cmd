@echo off
setlocal EnableExtensions

rem Build e testes do decodificador portatil + diagnostico HID.
rem Nao instala driver e nao altera a configuracao do Windows.

call :build_tests
if errorlevel 1 exit /b 1

call :build_probe
if errorlevel 1 exit /b 1

probe.exe > interfaces.txt
type interfaces.txt

echo.
echo Testes e diagnostico concluidos. Envie interfaces.txt se o PG-9021
echo nao aparecer (pode ocultar identificadores Bluetooth pessoais).
pause
exit /b 0

:build_tests
echo [1/2] Compilando testes sinteticos...
cl /nologo /W4 /WX /O2 /TC decoder.c gamepad.c test.c /Fe:test.exe
if errorlevel 1 exit /b 1
test.exe
if errorlevel 1 exit /b 1
exit /b 0

:build_probe
echo [2/2] Compilando probe...
cl /nologo /W4 /WX /O2 /TC probe.c decoder.c /Fe:probe.exe
if errorlevel 1 exit /b 1
exit /b 0
