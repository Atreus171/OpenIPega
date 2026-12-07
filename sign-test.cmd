@echo off
setlocal EnableExtensions

rem Assina o catalogo com um certificado de teste JA existente.
rem Este script NAO cria certificado, NAO instala confianca e NAO ativa
rem testsigning. Ele apenas chama o signtool.
rem
rem Uso:
rem   sign-test.cmd <thumbprint> --yes
rem
rem O certificado deve estar no repositorio My do usuario (ou use /sm
rem manualmente) e confiavel na VM de teste.

set "ROOT=%~dp0"
set "SIGNTOOL=C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
set "CAT=%ROOT%driver\out\openipega.cat"
set "THUMB=%~1"
set "CONFIRM=%~2"

if /I "%CONFIRM%" NEQ "--yes" (
    echo Recusado: passe --yes explicitamente.
    echo Uso: sign-test.cmd ^<thumbprint^> --yes
    exit /b 2
)
if "%THUMB%"=="" (
    echo ERRO: informe o thumbprint do certificado de teste.
    exit /b 2
)
if not exist "%SIGNTOOL%" (
    echo ERRO: signtool.exe nao encontrado em "%SIGNTOOL%".
    exit /b 1
)
if not exist "%CAT%" (
    echo ERRO: catalogo ausente. Rode build-driver.cmd e Inf2Cat antes.
    exit /b 1
)

"%SIGNTOOL%" sign /fd SHA256 /a /sha1 "%THUMB%" /s My "%CAT%"
if errorlevel 1 (
    echo.
    echo Falha ao assinar. Verifique o thumbprint e o certificado.
    exit /b 1
)

"%SIGNTOOL%" verify /pa /v "%CAT%"
if errorlevel 1 (
    echo.
    echo Aviso: verify /pa falhou. Em modo de teste use verify /kp ou
    echo confira a cadeia do certificado na VM.
    exit /b 1
)

echo.
echo Catalogo assinado: %CAT%
echo Lembrete: testsigning deve estar ativo e o certificado confiavel na VM.
exit /b 0
