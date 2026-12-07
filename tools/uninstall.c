/*
 * OpenIPega - removedor do dispositivo raiz.
 *
 * Procura dispositivos cujo HardwareID seja Root\OpenIPega e chama DIF_REMOVE.
 * Exige --yes. Nao apaga arquivos de driver do DriverStore (isso e feito, se
 * desejado, com pnputil /delete-driver).
 *
 * Uso:
 *   uninstall.exe --yes
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <wchar.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "advapi32.lib")

static const wchar_t *kHardwareId = L"Root\\OpenIPega";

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

static BOOL MatchesHardwareId(HDEVINFO list, SP_DEVINFO_DATA *devInfo)
{
    DWORD type = 0;
    DWORD required = 0;
    WCHAR *buffer;
    BOOL match = FALSE;

    SetupDiGetDeviceRegistryPropertyW(list, devInfo, SPDRP_HARDWAREID,
                                      &type, NULL, 0, &required);
    if (required == 0) {
        return FALSE;
    }

    buffer = (WCHAR *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, required);
    if (!buffer) {
        return FALSE;
    }

    if (SetupDiGetDeviceRegistryPropertyW(list, devInfo, SPDRP_HARDWAREID,
                                          &type, (BYTE *)buffer, required,
                                          NULL)) {
        match = (_wcsicmp(buffer, kHardwareId) == 0) ? TRUE : FALSE;
    }

    HeapFree(GetProcessHeap(), 0, buffer);
    return match;
}

int wmain(int argc, wchar_t **argv)
{
    HDEVINFO list;
    SP_DEVINFO_DATA devInfo;
    DWORD index = 0;
    BOOL confirmed = FALSE;
    int removed = 0;
    int i;

    for (i = 1; i < argc; i++) {
        if (wcscmp(argv[i], L"--yes") == 0) {
            confirmed = TRUE;
        }
    }

    if (!confirmed) {
        wprintf(L"Recusado: e preciso passar --yes para remover o driver.\n");
        return 2;
    }
    if (!IsAdministrator()) {
        wprintf(L"ERRO: execute como administrador.\n");
        return 1;
    }

    list = SetupDiGetClassDevsW(NULL, NULL, NULL,
                                DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (list == INVALID_HANDLE_VALUE) {
        wprintf(L"ERRO: SetupDiGetClassDevs: %lu\n", GetLastError());
        return 1;
    }

    ZeroMemory(&devInfo, sizeof(devInfo));
    devInfo.cbSize = sizeof(devInfo);

    while (SetupDiEnumDeviceInfo(list, index, &devInfo)) {
        index++;

        if (!MatchesHardwareId(list, &devInfo)) {
            continue;
        }

        if (SetupDiCallClassInstaller(DIF_REMOVE, list, &devInfo)) {
            wprintf(L"Dispositivo %lu removido.\n", index);
            removed++;
        } else {
            wprintf(L"ERRO ao remover dispositivo %lu: %lu\n",
                    index, GetLastError());
        }
    }

    SetupDiDestroyDeviceInfoList(list);

    if (removed == 0) {
        wprintf(L"Nenhum dispositivo Root\\OpenIPega presente.\n");
    } else {
        wprintf(L"%d dispositivo(s) removido(s).\n", removed);
        wprintf(L"Para remover o pacote do DriverStore, use:\n"
                L"  pnputil /enum-drivers\n"
                L"  pnputil /delete-driver oemNN.inf /uninstall\n");
    }

    return 0;
}
