@echo off
setlocal EnableExtensions

rem Build do driver KMDF/VHF usando o WDK portatil (NuGet) + SDK instalado.
rem Nao instala nada e nao altera a configuracao de seguranca do Windows.

set "ROOT=%~dp0"
set "WDK=%ROOT%tools\wdk\pkg\c"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "VC=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"

if not exist "%VC%" (
    echo ERRO: vcvars64.bat nao encontrado em "%VC%".
    exit /b 1
)
if not exist "%WDK%\Include\10.0.26100.0\km\ntddk.h" (
    echo ERRO: WDK portatil nao encontrado em "%WDK%".
    exit /b 1
)
if not exist "%SDK%\Include\10.0.26100.0\shared\hidclass.h" (
    echo ERRO: SDK do Windows sem shared\hidclass.h em "%SDK%".
    exit /b 1
)

call "%VC%" >nul 2>&1
if errorlevel 1 (
    echo ERRO: falha ao inicializar o ambiente do Visual Studio.
    exit /b 1
)

if not exist "%ROOT%driver\out" mkdir "%ROOT%driver\out"

set "INCS=/I"%WDK%\Include\10.0.26100.0\km" /I"%WDK%\Include\10.0.26100.0\km\crt" /I"%WDK%\Include\10.0.26100.0\shared" /I"%SDK%\Include\10.0.26100.0\shared" /I"%SDK%\Include\10.0.26100.0\ucrt" /I"%WDK%\Include\wdf\kmdf\1.15""
set "LIBS=/LIBPATH:"%WDK%\Lib\10.0.26100.0\km\x64" /LIBPATH:"%WDK%\Lib\wdf\kmdf\x64\1.15""
set "DEFS=/D_AMD64_ /DAMD64 /D_WIN64 /DNTDDI_VERSION=0x0A00000C /D_WIN32_WINNT=0x0A00 /DPOOL_NX_OPTIN=1 /DINITGUID"
set "CFLAGS=/nologo /c /kernel /W4 /O2 /GS /wd4324 %DEFS% %INCS%"

cd /d "%ROOT%"

cl %CFLAGS% /Fo:"driver\out\driver.obj" driver\driver.c
if errorlevel 1 goto :fail

cl %CFLAGS% /Fo:"driver\out\vhf.obj" driver\vhf.c
if errorlevel 1 goto :fail

cl %CFLAGS% /Fo:"driver\out\hidclient.obj" driver\hidclient.c
if errorlevel 1 goto :fail

cl %CFLAGS% /Fo:"driver\out\decoder.obj" decoder.c
if errorlevel 1 goto :fail

cl %CFLAGS% /Fo:"driver\out\gamepad.obj" gamepad.c
if errorlevel 1 goto :fail

link /nologo /DRIVER /SUBSYSTEM:NATIVE /ENTRY:FxDriverEntry /NODEFAULTLIB /MACHINE:X64 /OUT:"driver\out\OpenIPega.sys" ^
    "driver\out\driver.obj" "driver\out\vhf.obj" "driver\out\hidclient.obj" ^
    "driver\out\decoder.obj" "driver\out\gamepad.obj" ^
    %LIBS% wdfdriverentry.lib wdfldr.lib vhfkm.lib ntoskrnl.lib hal.lib wdm.lib BufferOverflowK.lib libcntpr.lib
if errorlevel 1 goto :fail

echo.
if exist "driver\OpenIPega.inf" copy /y "driver\OpenIPega.inf" "driver\out\OpenIPega.inf" >nul
echo Build concluido: driver\out\OpenIPega.sys
exit /b 0

:fail
echo.
echo Build falhou.
exit /b 1
