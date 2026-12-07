/*
 * OpenIPega - driver KMDF que expõe um gamepad HID virtual via VHF.
 *
 * Arquitetura (fase 1):
 *   - driver de função para o dispositivo raiz Root\OpenIPega;
 *   - vhf.sys como filtro inferior, criando o dispositivo HID virtual;
 *   - cliente HID em modo kernel que enumera as interfaces HID do PG-9021 e
 *     lê os relatórios 7 (gamepad) e 2 (Consumer/Home);
 *   - teclado e mouse do mesmo controle são ignorados por padrão.
 *
 * O driver NÃO suprime teclas e NÃO instala filtro de teclado. A supressão
 * seletiva é uma fase separada e não faz parte deste binário.
 */
#pragma once

#include <ntddk.h>
#include <wdf.h>
#include <hidclass.h>
#include <vhf.h>

#include "../decoder.h"
#include "../gamepad.h"

#define OPENIPEGA_VID 0x1949
#define OPENIPEGA_PID_BT 0x0404
#define OPENIPEGA_PID_USB 0x0402

/* PID do gamepad virtual. Não coincide com o PID físico, para que a
 * enumeração do driver nunca abra o próprio dispositivo virtual. */
#define OPENIPEGA_VIRTUAL_PID 0x9021

#define OPENIPEGA_POOL_TAG 'gePI'
#define OPENIPEGA_PATH_MAX 512
#define OPENIPEGA_READ_BUFFER 256
#define OPENIPEGA_SCAN_INTERVAL_MS 2000
#define OPENIPEGA_HOME_TIMER_MS 50

typedef struct _OPENIPEGA_CONTEXT OPENIPEGA_CONTEXT, *POPENIPEGA_CONTEXT;
typedef struct _IPEGA_STREAM IPEGA_STREAM, *PIPEGA_STREAM;

struct _IPEGA_STREAM {
    LIST_ENTRY Link;
    POPENIPEGA_CONTEXT Owner;
    WCHAR Path[OPENIPEGA_PATH_MAX];
    HANDLE Handle;
    PETHREAD ThreadObject;
    KEVENT StopEvent;
    HANDLE ReadEventHandle;
    PKEVENT ReadEvent;
    IO_STATUS_BLOCK Iosb;
    volatile LONG Stop;
    volatile LONG Dead;
};

struct _OPENIPEGA_CONTEXT {
    WDFDEVICE Device;
    VHFHANDLE Vhf;
    WDFTIMER HomeTimer;
    WDFWAITLOCK StreamsLock;
    LIST_ENTRY Streams;
    ULONG StreamCount;
    BOOLEAN HadStreams;
    KSPIN_LOCK StateLock;
    Ipega State;
    UCHAR VhfReport[IPEGA_GAMEPAD_REPORT_SIZE];
    volatile LONG VhfReady;
    volatile LONG VhfStopping;
    KEVENT ScanStopEvent;
    PETHREAD ScanThreadObject;
    volatile LONG Stopping;
    BOOLEAN AllowKeyboard;
};

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(OPENIPEGA_CONTEXT, IpegaRootGetContext);

/* driver.c */
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD IpegaEvtDeviceAdd;
EVT_WDF_OBJECT_CONTEXT_CLEANUP IpegaEvtDeviceCleanup;
EVT_WDF_TIMER IpegaHomeTimer;

uint64_t IpegaNowMs(VOID);
VOID IpegaSubmitLatest(POPENIPEGA_CONTEXT Ctx);
VOID IpegaResetState(POPENIPEGA_CONTEXT Ctx);

/* vhf.c */
NTSTATUS IpegaVhfCreate(POPENIPEGA_CONTEXT Ctx);
VOID IpegaVhfDestroy(POPENIPEGA_CONTEXT Ctx);
VOID IpegaVhfSubmit(POPENIPEGA_CONTEXT Ctx, const UCHAR *Report, ULONG Length);
EVT_VHF_READY_FOR_NEXT_READ_REPORT IpegaVhfReady;

/* hidclient.c */
NTSTATUS IpegaStartScan(POPENIPEGA_CONTEXT Ctx);
VOID IpegaStopScan(POPENIPEGA_CONTEXT Ctx);
VOID IpegaScanOnce(POPENIPEGA_CONTEXT Ctx);
VOID IpegaReapStreams(POPENIPEGA_CONTEXT Ctx);
VOID IpegaStopStream(PIPEGA_STREAM Stream);
