/*
 * OpenIPega - instalador do dispositivo raiz.
 *
 * Cria o dispositivo Root\OpenIPega e instala o pacote OpenIPega.inf.
 * Exige privilegios de administrador e confirmacao explicita (--yes), porque
 * instalar um driver experimental nao assinado pode deixar o sistema em
 * estado de teste. Leia o README antes.
 *
 * Uso:
 *   install.exe <caminho\OpenIPega.inf> --yes
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
#include <newdev.h>
#include <stdio.h>
#include <wchar.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "newdev.lib")
#pragma comment(lib, "advapi32.lib")

static const wchar_t *kHardwareId = L"Root\\OpenIPega";
static const GUID kClassGuid =
    {0x745a17a0, 0x74d3, 0x11d0, {0xb6, 0xfe, 0x00, 0xa0, 0xc9, 0x0f, 0x57, 0xda}};

static BOOL IsAdministrator(void)
{
    HANDLE token = NULL;
    TOKEN_ELEVATION elevation;
    DWORD size = sizeof(elevation);
    BOOL admin = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return FALSE;
    }
    if (GetTokenInformation(token, TokenElevation, &elevation,
                            size, &size)) {
        admin = elevation.TokenIsElevated ? TRUE : FALSE;
    }
    CloseHandle(token);
    return admin;
}

static int CreateRootDevice(PWSTR infPath)
{
    HDEVINFO list;
    SP_DEVINFO_DATA devInfo;
    static const WCHAR hardwareIds[] = L"Root\\OpenIPega\0";
    DWORD required;
    BOOL reboot = FALSE;
    WCHAR fullInf[MAX_PATH];
    WCHAR directory[MAX_PATH];

    if (!GetFullPathNameW(infPath, MAX_PATH, fullInf, NULL)) {
        wprintf(L"ERRO: caminho do INF invalido: %ls\n", infPath);
        return 1;
    }
    if (GetFileAttributesW(fullInf) == INVALID_FILE_ATTRIBUTES) {
        wprintf(L"ERRO: INF nao encontrado: %ls\n", fullInf);
        return 1;
    }

    wcscpy_s(directory, MAX_PATH, fullInf);
    {
        WCHAR *slash = wcsrchr(directory, L'\\');
        if (slash) {
            *slash = 0;
        }
    }
    {
        WCHAR sysPath[MAX_PATH];
        swprintf_s(sysPath, MAX_PATH, L"%ls\\OpenIPega.sys", directory);
        if (GetFileAttributesW(sysPath) == INVALID_FILE_ATTRIBUTES) {
            wprintf(L"ERRO: OpenIPega.sys nao esta junto do INF (%ls).\n",
                    sysPath);
            return 1;
        }
    }

    list = SetupDiCreateDeviceInfoList(&kClassGuid, NULL);
    if (list == INVALID_HANDLE_VALUE) {
        wprintf(L"ERRO: SetupDiCreateDeviceInfoList: %lu\n", GetLastError());
        return 1;
    }

    ZeroMemory(&devInfo, sizeof(devInfo));
    devInfo.cbSize = sizeof(devInfo);

    if (!SetupDiCreateDeviceInfoW(list, L"OpenIPega", &kClassGuid, NULL,
                                  NULL, DICD_GENERATE_ID, &devInfo)) {
        wprintf(L"ERRO: SetupDiCreateDeviceInfo: %lu\n", GetLastError());
        SetupDiDestroyDeviceInfoList(list);
        return 1;
    }

    /* SPDRP_HARDWAREID é REG_MULTI_SZ: exige dois terminadores nulos. */
    required = (DWORD)sizeof(hardwareIds);
    if (!SetupDiSetDeviceRegistryPropertyW(list, &devInfo, SPDRP_HARDWAREID,
                                           (const BYTE *)hardwareIds,
                                           required)) {
        wprintf(L"ERRO: SetupDiSetDeviceRegistryProperty: %lu\n",
                GetLastError());
        SetupDiDestroyDeviceInfoList(list);
        return 1;
    }

    if (!SetupDiCallClassInstaller(DIF_REGISTERDEVICE, list, &devInfo)) {
        wprintf(L"ERRO: DIF_REGISTERDEVICE: %lu\n", GetLastError());
        SetupDiDestroyDeviceInfoList(list);
        return 1;
    }

    wprintf(L"Dispositivo raiz criado. Instalando driver...\n");

    if (!UpdateDriverForPlugAndPlayDevicesW(NULL, kHardwareId, fullInf,
                                            INSTALLFLAG_FORCE, &reboot)) {
        wprintf(L"ERRO: UpdateDriverForPlugAndPlayDevices: %lu\n",
                GetLastError());
        wprintf(L"O dispositivo raiz foi criado; use uninstall.exe para "
                L"remove-lo.\n");
        SetupDiDestroyDeviceInfoList(list);
        return 1;
    }

    SetupDiDestroyDeviceInfoList(list);

    if (reboot) {
        wprintf(L"Instalacao concluida. Reinicie o Windows para concluir.\n");
    } else {
        wprintf(L"Instalacao concluida.\n");
    }
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    int i;
    BOOL confirmed = FALSE;
    PWSTR infPath = NULL;

    for (i = 1; i < argc; i++) {
        if (wcscmp(argv[i], L"--yes") == 0) {
            confirmed = TRUE;
        } else if (!infPath) {
            infPath = argv[i];
        }
    }

    if (!infPath) {
        wprintf(L"Uso: install.exe <caminho\\OpenIPega.inf> --yes\n");
        return 2;
    }
    if (!confirmed) {
        wprintf(L"Recusado: e preciso passar --yes para instalar um driver "
                L"experimental.\n");
        return 2;
    }
    if (!IsAdministrator()) {
        wprintf(L"ERRO: execute como administrador.\n");
        return 1;
    }

    return CreateRootDevice(infPath);
}
