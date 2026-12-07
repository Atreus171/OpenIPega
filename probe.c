/*
 * OpenIPega - diagnóstico HID somente leitura e captura explícita.
 *
 * Modos:
 *   probe.exe                         lista interfaces iPega (VID 1949/PID 0404/0402)
 *   probe.exe --all                   lista todas as interfaces HID
 *   probe.exe --vid 1949 --pid 0404   filtra por VID/PID
 *   probe.exe capture [--index N]     captura relatórios da interface escolhida
 *
 * A captura abre somente a interface selecionada. Teclados são recusados por
 * padrão para não coletar teclas de outros dispositivos.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <initguid.h>
#include <hidclass.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>

#include "decoder.h"

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "cfgmgr32.lib")

#define IPEGA_VID 0x1949
#define IPEGA_PID_BT 0x0404
#define IPEGA_PID_USB 0x0402

typedef struct {
    WCHAR *path;
    HIDD_ATTRIBUTES attr;
    USHORT usage_page;
    USHORT usage;
    BOOLEAN has_usage;
} HID_INFO;

typedef struct {
    BOOL all;
    BOOL has_vid;
    BOOL has_pid;
    USHORT vid;
    USHORT pid;
} FILTER;

typedef struct {
    const char *mode;
    FILTER filter;
    int index;
    BOOL index_set;
    BOOL allow_any;
    BOOL allow_keyboard;
    unsigned int duration_sec;
} OPTIONS;

static volatile LONG g_stop;

/* ------------------------------------------------------------------ */
/* Utilidades                                                         */
/* ------------------------------------------------------------------ */

static char *wide_to_utf8(const WCHAR *w)
{
    int needed;
    char *out;

    if (!w) {
        return NULL;
    }

    needed = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        return NULL;
    }

    out = (char *)malloc((size_t)needed);
    if (!out) {
        return NULL;
    }

    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, needed, NULL, NULL) <= 0) {
        free(out);
        return NULL;
    }
    return out;
}

static void print_wide(const WCHAR *w)
{
    char *s = wide_to_utf8(w);

    if (s) {
        printf("%s", s);
        free(s);
    }
}

static void print_multi_sz(const WCHAR *value, const char *prefix)
{
    const WCHAR *p = value;

    if (!value || !value[0]) {
        printf("%s(nenhum)\n", prefix);
        return;
    }

    while (*p) {
        printf("%s", prefix);
        print_wide(p);
        printf("\n");
        p += wcslen(p) + 1;
    }
}

static BOOL parse_hex(const char *text, USHORT *out)
{
    char *end = NULL;
    unsigned long value;

    if (!text || !out) {
        return FALSE;
    }

    value = strtoul(text, &end, 16);
    if (!end || *end != '\0' || value > 0xFFFFul) {
        return FALSE;
    }

    *out = (USHORT)value;
    return TRUE;
}

static BOOL parse_uint(const char *text, unsigned int *out)
{
    char *end = NULL;
    unsigned long value;

    if (!text || !out) {
        return FALSE;
    }

    value = strtoul(text, &end, 10);
    if (!end || *end != '\0' || value > 0x7FFFFFFFul) {
        return FALSE;
    }

    *out = (unsigned int)value;
    return TRUE;
}

static BOOL default_ipega_filter(const FILTER *filter, const HIDD_ATTRIBUTES *attr)
{
    if (filter->has_vid && attr->VendorID != filter->vid) {
        return FALSE;
    }
    if (filter->has_pid && attr->ProductID != filter->pid) {
        return FALSE;
    }
    if (filter->has_vid || filter->has_pid) {
        return TRUE;
    }
    if (filter->all) {
        return TRUE;
    }

    return attr->VendorID == IPEGA_VID &&
           (attr->ProductID == IPEGA_PID_BT || attr->ProductID == IPEGA_PID_USB);
}

static BOOL is_ipega(const HIDD_ATTRIBUTES *attr)
{
    return attr->VendorID == IPEGA_VID &&
           (attr->ProductID == IPEGA_PID_BT || attr->ProductID == IPEGA_PID_USB);
}

static BOOL is_keyboard_or_mouse(const HID_INFO *info)
{
    if (!info->has_usage) {
        return FALSE;
    }

    return info->usage_page == 0x01 &&
           (info->usage == 0x06 || info->usage == 0x02);
}

/* ------------------------------------------------------------------ */
/* Enumeração                                                         */
/* ------------------------------------------------------------------ */

static void print_access(const WCHAR *path)
{
    HANDLE h;
    BOOL read_ok = FALSE;
    BOOL write_ok = FALSE;
    DWORD read_err = 0;
    DWORD write_err = 0;

    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        read_ok = TRUE;
        CloseHandle(h);
    } else {
        read_err = GetLastError();
    }

    h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                    0, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        write_ok = TRUE;
        CloseHandle(h);
    } else {
        write_err = GetLastError();
    }

    printf("    Acesso: leitura=%s", read_ok ? "sim" : "nao");
    if (!read_ok) {
        printf(" (erro %lu)", (unsigned long)read_err);
    }
    printf(" escrita=%s", write_ok ? "sim" : "nao");
    if (!write_ok) {
        printf(" (erro %lu)", (unsigned long)write_err);
    }
    printf("\n");
}

static void print_value_caps(HANDLE h)
{
    PHIDP_PREPARSED_DATA pp = NULL;
    HIDP_CAPS caps;
    USHORT count = 0;
    HIDP_VALUE_CAPS *values = NULL;
    USHORT i;

    if (!HidD_GetPreparsedData(h, &pp)) {
        return;
    }
    if (HidP_GetCaps(pp, &caps) != HIDP_STATUS_SUCCESS) {
        HidD_FreePreparsedData(pp);
        return;
    }

    count = caps.NumberInputValueCaps;
    if (count > 0) {
        values = (HIDP_VALUE_CAPS *)calloc(count, sizeof(*values));
        if (values) {
            if (HidP_GetValueCaps(HidP_Input, values, &count, pp) ==
                HIDP_STATUS_SUCCESS) {
                printf("    Valores de entrada (%u):\n", (unsigned)count);
                for (i = 0; i < count; i++) {
                    const HIDP_VALUE_CAPS *v = &values[i];
                    printf("      UP=%04X U=%04X%s RID=%u bits=%u "
                           "logical=%ld..%ld physical=%ld..%ld\n",
                           v->UsagePage,
                           v->IsRange ? v->Range.UsageMin : v->NotRange.Usage,
                           v->IsRange ? "+" : "",
                           v->ReportID, v->BitSize,
                           (long)v->LogicalMin, (long)v->LogicalMax,
                           (long)v->PhysicalMin, (long)v->PhysicalMax);
                }
            }
            free(values);
        }
    }

    printf("    Botoes de entrada: %u\n", (unsigned)caps.NumberInputButtonCaps);
    printf("    Relatorios: entrada=%u saida=%u feature=%u\n",
           (unsigned)caps.InputReportByteLength,
           (unsigned)caps.OutputReportByteLength,
           (unsigned)caps.FeatureReportByteLength);
    printf("    Colecoes de link: %u\n",
           (unsigned)caps.NumberLinkCollectionNodes);

    HidD_FreePreparsedData(pp);
}

static void print_device_details(HDEVINFO set, PSP_DEVINFO_DATA dev_info,
                                 const WCHAR *path, const HID_INFO *info)
{
    WCHAR buffer[1024];
    DWORD needed = 0;
    DEVPROPTYPE type = 0;
    GUID container = {0};
    DEVINST dev_inst = 0;
    DEVINST parent = 0;
    WCHAR parent_id[MAX_DEVICE_ID_LEN];
    HANDLE h;
    PHIDP_PREPARSED_DATA pp = NULL;
    HIDP_CAPS caps;
    WCHAR name[256];
    WCHAR manufacturer[256];
    WCHAR serial[256];

    printf("  Path: ");
    print_wide(path);
    printf("\n");

    if (SetupDiGetDeviceInstanceIdW(set, dev_info, buffer,
                                   (DWORD)(sizeof(buffer) / sizeof(buffer[0])),
                                   &needed)) {
        printf("  Instancia: ");
        print_wide(buffer);
        printf("\n");

        if (CM_Locate_DevNodeW(&dev_inst, buffer, CM_LOCATE_DEVNODE_NORMAL) ==
            CR_SUCCESS) {
            if (CM_Get_Parent(&parent, dev_inst, 0) == CR_SUCCESS &&
                CM_Get_Device_IDW(parent, parent_id,
                                  (ULONG)(sizeof(parent_id) / sizeof(parent_id[0])),
                                  0) == CR_SUCCESS) {
                printf("  Parente: ");
                print_wide(parent_id);
                printf("\n");
            }
        }
    }

    if (SetupDiGetDeviceRegistryPropertyW(set, dev_info, SPDRP_HARDWAREID, NULL,
                                          (PBYTE)buffer, sizeof(buffer),
                                          &needed)) {
        print_multi_sz(buffer, "  HardwareID: ");
    }
    if (SetupDiGetDeviceRegistryPropertyW(set, dev_info, SPDRP_COMPATIBLEIDS,
                                          NULL, (PBYTE)buffer, sizeof(buffer),
                                          &needed)) {
        print_multi_sz(buffer, "  CompatibleID: ");
    }
    if (SetupDiGetDevicePropertyW(set, dev_info, &DEVPKEY_Device_ContainerId,
                                  &type, (PBYTE)&container, sizeof(container),
                                  &needed, 0) &&
        type == DEVPROP_TYPE_GUID) {
        printf("  Container: {%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\n",
               (unsigned long)container.Data1, container.Data2, container.Data3,
               container.Data4[0], container.Data4[1], container.Data4[2],
               container.Data4[3], container.Data4[4], container.Data4[5],
               container.Data4[6], container.Data4[7]);
    }

    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
    }

    if (h != INVALID_HANDLE_VALUE) {
        name[0] = 0;
        manufacturer[0] = 0;
        serial[0] = 0;
        if (HidD_GetProductString(h, name, sizeof(name)) && name[0]) {
            printf("  Produto: ");
            print_wide(name);
            printf("\n");
        }
        if (HidD_GetManufacturerString(h, manufacturer, sizeof(manufacturer)) &&
            manufacturer[0]) {
            printf("  Fabricante: ");
            print_wide(manufacturer);
            printf("\n");
        }
        if (HidD_GetSerialNumberString(h, serial, sizeof(serial)) && serial[0]) {
            printf("  Serial: ");
            print_wide(serial);
            printf("\n");
        }

        if (HidD_GetPreparsedData(h, &pp) &&
            HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
            printf("  UsagePage=%04X Usage=%04X\n",
                   (unsigned)caps.UsagePage, (unsigned)caps.Usage);
            print_value_caps(h);
        }
        if (pp) {
            HidD_FreePreparsedData(pp);
            pp = NULL;
        }

        CloseHandle(h);
    } else {
        printf("  (nao foi possivel abrir para metadados; erro %lu)\n",
               (unsigned long)GetLastError());
    }

    if (info->has_usage) {
        printf("  Usage (interface): %04X:%04X\n",
               (unsigned)info->usage_page, (unsigned)info->usage);
    }
    print_access(path);
}

static HID_INFO *enumerate_hid(const FILTER *filter, BOOL print, size_t *out_count)
{
    GUID hid_guid;
    HDEVINFO set;
    HID_INFO *items = NULL;
    size_t count = 0;
    size_t capacity = 0;
    DWORD index;

    *out_count = 0;
    HidD_GetHidGuid(&hid_guid);

    set = SetupDiGetClassDevsW(&hid_guid, NULL, NULL,
                               DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "SetupDiGetClassDevs falhou: %lu\n",
                (unsigned long)GetLastError());
        return NULL;
    }

    for (index = 0;; index++) {
        SP_DEVICE_INTERFACE_DATA interface_data;
        PSP_DEVICE_INTERFACE_DETAIL_DATA_W detail = NULL;
        SP_DEVINFO_DATA dev_info;
        DWORD needed = 0;
        HID_INFO info;
        HANDLE h;
        PHIDP_PREPARSED_DATA pp = NULL;
        HIDP_CAPS caps;
        BOOLEAN open_ok = FALSE;
        BOOLEAN match;

        ZeroMemory(&interface_data, sizeof(interface_data));
        interface_data.cbSize = sizeof(interface_data);

        if (!SetupDiEnumDeviceInterfaces(set, NULL, &hid_guid, index,
                                         &interface_data)) {
            break;
        }

        ZeroMemory(&dev_info, sizeof(dev_info));
        dev_info.cbSize = sizeof(dev_info);

        if (!SetupDiGetDeviceInterfaceDetailW(set, &interface_data, NULL, 0,
                                              &needed, &dev_info)) {
            if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed == 0) {
                continue;
            }
        }

        detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)malloc(needed);
        if (!detail) {
            break;
        }
        ZeroMemory(detail, needed);
        detail->cbSize = sizeof(*detail);

        if (!SetupDiGetDeviceInterfaceDetailW(set, &interface_data, detail,
                                              needed, &needed, &dev_info)) {
            free(detail);
            continue;
        }

        ZeroMemory(&info, sizeof(info));
        info.path = _wcsdup(detail->DevicePath);
        free(detail);
        if (!info.path) {
            break;
        }

        h = CreateFileW(info.path, GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            h = CreateFileW(info.path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, 0, NULL);
        }
        if (h != INVALID_HANDLE_VALUE) {
            info.attr.Size = sizeof(info.attr);
            if (HidD_GetAttributes(h, &info.attr)) {
                open_ok = TRUE;
            }

            if (open_ok && HidD_GetPreparsedData(h, &pp) &&
                HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
                info.usage_page = caps.UsagePage;
                info.usage = caps.Usage;
                info.has_usage = TRUE;
            }
            if (pp) {
                HidD_FreePreparsedData(pp);
                pp = NULL;
            }
            CloseHandle(h);
        }

        if (!open_ok) {
            free(info.path);
            continue;
        }

        match = (BOOLEAN)default_ipega_filter(filter, &info.attr);

        if (print && match) {
            printf("[%u] VID=%04X PID=%04X REV=%04X ", (unsigned)count,
                   (unsigned)info.attr.VendorID,
                   (unsigned)info.attr.ProductID,
                   (unsigned)info.attr.VersionNumber);
            if (is_ipega(&info.attr)) {
                printf("(iPega)");
            }
            if (is_keyboard_or_mouse(&info)) {
                printf(" [teclado/mouse]");
            }
            printf("\n");
            print_device_details(set, &dev_info, info.path, &info);
            printf("\n");
        }

        if (match) {
            if (count == capacity) {
                size_t new_capacity = capacity ? capacity * 2 : 8;
                HID_INFO *new_items = (HID_INFO *)realloc(
                    items, new_capacity * sizeof(*items));
                if (!new_items) {
                    free(info.path);
                    break;
                }
                items = new_items;
                capacity = new_capacity;
            }
            items[count++] = info;
        } else {
            free(info.path);
        }
    }

    SetupDiDestroyDeviceInfoList(set);
    *out_count = count;
    return items;
}

static void free_hid_items(HID_INFO *items, size_t count)
{
    size_t i;

    for (i = 0; i < count; i++) {
        free(items[i].path);
    }
    free(items);
}

/* ------------------------------------------------------------------ */
/* Captura                                                            */
/* ------------------------------------------------------------------ */

static BOOL WINAPI ctrl_handler(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        InterlockedExchange(&g_stop, 1);
        return TRUE;
    }
    return FALSE;
}

static void print_buttons(uint16_t buttons)
{
    struct {
        uint16_t mask;
        const char *name;
    } names[] = {
        {IPEGA_BTN_A, "A"},       {IPEGA_BTN_B, "B"},
        {IPEGA_BTN_X, "X"},       {IPEGA_BTN_Y, "Y"},
        {IPEGA_BTN_LB, "LB"},     {IPEGA_BTN_RB, "RB"},
        {IPEGA_BTN_SELECT, "Select"}, {IPEGA_BTN_START, "Start"},
        {IPEGA_BTN_L3, "L3"},     {IPEGA_BTN_R3, "R3"},
    };
    size_t i;
    BOOL first = TRUE;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (buttons & names[i].mask) {
            printf("%s%s", first ? "" : "+", names[i].name);
            first = FALSE;
        }
    }
    if (first) {
        printf("nenhum");
    }
}

static void print_capture_line(const uint8_t *data, unsigned int length,
                               const Ipega *state)
{
    unsigned int i;

    printf("len=%u:", length);
    for (i = 0; i < length && i < 32; i++) {
        printf(" %02X", data[i]);
    }
    if (length > 32) {
        printf(" ...");
    }

    if (length >= 1 && data[0] == IPEGA_REPORT_ID_GAMEPAD) {
        printf(" | LX=%u LY=%u RX=%u RY=%u hat=%u LT=%u RT=%u botoes=",
               (unsigned)state->lx, (unsigned)state->ly,
               (unsigned)state->rx, (unsigned)state->ry,
               (unsigned)state->hat, (unsigned)state->lt,
               (unsigned)state->rt);
        print_buttons(state->buttons);
    } else if (length >= 1 && data[0] == IPEGA_REPORT_ID_HOME) {
        printf(" | Home=%s", state->home ? "pressionado" : "solto");
    }

    printf("\n");
    fflush(stdout);
}

static int capture(const OPTIONS *options)
{
    FILTER filter = options->filter;
    HID_INFO *items = NULL;
    size_t count = 0;
    size_t selected;
    HANDLE h = INVALID_HANDLE_VALUE;
    HANDLE read_event = NULL;
    HANDLE stop_event = NULL;
    Ipega state;
    uint8_t buffer[256];
    ULONGLONG start_tick;
    int result = 1;
    char line[64];

    items = enumerate_hid(&filter, TRUE, &count);
    if (!items || count == 0) {
        fprintf(stderr, "Nenhuma interface HID correspondente encontrada.\n");
        free_hid_items(items, count);
        return 2;
    }

    if (options->index_set) {
        if (options->index < 0 || (size_t)options->index >= count) {
            fprintf(stderr, "Indice invalido; use 0..%u.\n",
                    (unsigned)(count - 1));
            free_hid_items(items, count);
            return 1;
        }
        selected = (size_t)options->index;
    } else if (count == 1) {
        selected = 0;
    } else {
        printf("\nSelecione a interface para captura (0..%u): ",
               (unsigned)(count - 1));
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) {
            fprintf(stderr, "Entrada cancelada.\n");
            free_hid_items(items, count);
            return 1;
        }
        {
            char *end = NULL;
            long value = strtol(line, &end, 10);
            if (end == line || value < 0 || (size_t)value >= count) {
                fprintf(stderr, "Selecao invalida.\n");
                free_hid_items(items, count);
                return 1;
            }
            selected = (size_t)value;
        }
    }

    if (is_keyboard_or_mouse(&items[selected]) && !options->allow_keyboard) {
        fprintf(stderr,
                "Recusado: a interface selecionada e teclado/mouse. "
                "Use --allow-keyboard apenas se souber o que esta fazendo.\n");
        free_hid_items(items, count);
        return 1;
    }

    printf("\nCapturando interface %u. Ctrl+C para parar.\n",
           (unsigned)selected);
    print_wide(items[selected].path);
    printf("\n");

    h = CreateFileW(items[selected].path, GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                    FILE_FLAG_OVERLAPPED, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "CreateFile falhou: %lu\n",
                (unsigned long)GetLastError());
        free_hid_items(items, count);
        return 3;
    }

    read_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!read_event || !stop_event) {
        fprintf(stderr, "CreateEvent falhou: %lu\n",
                (unsigned long)GetLastError());
        goto cleanup;
    }

    SetConsoleCtrlHandler(ctrl_handler, TRUE);
    ipega_reset(&state);
    start_tick = GetTickCount64();
    InterlockedExchange(&g_stop, 0);

    while (!g_stop) {
        OVERLAPPED ov;
        DWORD got = 0;
        DWORD wait_result;

        if (options->duration_sec != 0 &&
            (GetTickCount64() - start_tick) >=
                (ULONGLONG)options->duration_sec * 1000ull) {
            break;
        }

        ZeroMemory(&ov, sizeof(ov));
        ov.hEvent = read_event;
        ResetEvent(read_event);

        if (ReadFile(h, buffer, sizeof(buffer), NULL, &ov)) {
            if (!GetOverlappedResult(h, &ov, &got, FALSE)) {
                fprintf(stderr, "GetOverlappedResult falhou: %lu\n",
                        (unsigned long)GetLastError());
                break;
            }
        } else {
            DWORD err = GetLastError();
            if (err != ERROR_IO_PENDING) {
                fprintf(stderr, "ReadFile falhou: %lu\n", (unsigned long)err);
                break;
            }

            {
                HANDLE handles[2] = {read_event, stop_event};
                wait_result = WaitForMultipleObjects(2, handles, FALSE, 250);
            }

            if (wait_result == WAIT_OBJECT_0) {
                if (!GetOverlappedResult(h, &ov, &got, FALSE)) {
                    DWORD io_err = GetLastError();
                    if (io_err != ERROR_OPERATION_ABORTED) {
                        fprintf(stderr, "GetOverlappedResult falhou: %lu\n",
                                (unsigned long)io_err);
                    }
                    break;
                }
            } else if (wait_result == WAIT_TIMEOUT) {
                continue;
            } else {
                CancelIoEx(h, &ov);
                break;
            }
        }

        if (got > 0) {
            uint64_t now = (uint64_t)GetTickCount64();
            ipega_decode(&state, buffer, got, now);
            print_capture_line(buffer, got, &state);
        }
    }

    /* Solta Home e mostra o estado final. */
    if (ipega_tick(&state, (uint64_t)GetTickCount64())) {
        printf("Home auto-solto.\n");
    }

    result = 0;

cleanup:
    SetConsoleCtrlHandler(ctrl_handler, FALSE);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
    }
    if (read_event) {
        CloseHandle(read_event);
    }
    if (stop_event) {
        CloseHandle(stop_event);
    }
    free_hid_items(items, count);
    return result;
}

/* ------------------------------------------------------------------ */
/* CLI                                                                */
/* ------------------------------------------------------------------ */

static void usage(const char *exe)
{
    printf("Uso:\n");
    printf("  %s [list] [--all] [--vid HEX] [--pid HEX]\n", exe);
    printf("  %s capture [--vid HEX] [--pid HEX] [--index N] "
           "[--duration S] [--allow-any] [--allow-keyboard]\n", exe);
    printf("\nPadrao: lista somente iPega VID 1949 PID 0404/0402.\n");
    printf("A captura nunca le teclado/mouse sem --allow-keyboard.\n");
}

static BOOL parse_args(int argc, char **argv, OPTIONS *options)
{
    int i;

    ZeroMemory(options, sizeof(*options));
    options->mode = "list";
    options->index = -1;

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (!strcmp(arg, "list") || !strcmp(arg, "capture")) {
            options->mode = arg;
        } else if (!strcmp(arg, "--all")) {
            options->filter.all = TRUE;
        } else if (!strcmp(arg, "--vid") && i + 1 < argc) {
            if (!parse_hex(argv[++i], &options->filter.vid)) {
                return FALSE;
            }
            options->filter.has_vid = TRUE;
        } else if (!strcmp(arg, "--pid") && i + 1 < argc) {
            if (!parse_hex(argv[++i], &options->filter.pid)) {
                return FALSE;
            }
            options->filter.has_pid = TRUE;
        } else if (!strcmp(arg, "--index") && i + 1 < argc) {
            unsigned int value;
            if (!parse_uint(argv[++i], &value)) {
                return FALSE;
            }
            options->index = (int)value;
            options->index_set = TRUE;
        } else if (!strcmp(arg, "--duration") && i + 1 < argc) {
            if (!parse_uint(argv[++i], &options->duration_sec)) {
                return FALSE;
            }
        } else if (!strcmp(arg, "--allow-any")) {
            options->allow_any = TRUE;
        } else if (!strcmp(arg, "--allow-keyboard")) {
            options->allow_keyboard = TRUE;
        } else if (!strcmp(arg, "--help") || !strcmp(arg, "-h") ||
                   !strcmp(arg, "/?")) {
            return FALSE;
        } else {
            fprintf(stderr, "Argumento desconhecido: %s\n", arg);
            return FALSE;
        }
    }

    if (options->allow_any) {
        options->filter.all = TRUE;
    }

    return TRUE;
}

int main(int argc, char **argv)
{
    OPTIONS options;
    FILTER filter;
    HID_INFO *items;
    size_t count;

    if (!parse_args(argc, argv, &options)) {
        usage(argv[0]);
        return 1;
    }

    if (!strcmp(options.mode, "capture")) {
        return capture(&options);
    }

    filter = options.filter;
    items = enumerate_hid(&filter, TRUE, &count);
    if (!items || count == 0) {
        printf("Nenhuma interface HID encontrada com o filtro atual.\n");
        printf("Conecte o PG-9021 e rode novamente, ou use --all.\n");
        free_hid_items(items, count);
        return 2;
    }

    printf("Total: %u interface(s).\n", (unsigned)count);
    free_hid_items(items, count);
    return 0;
}
