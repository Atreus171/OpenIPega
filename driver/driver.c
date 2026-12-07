#include "openipega.h"

static BOOLEAN IpegaReadAllowKeyboard(WDFDEVICE Device)
{
    WDFKEY key = NULL;
    ULONG value = 0;
    NTSTATUS status;
    DECLARE_CONST_UNICODE_STRING(valueName, L"AllowKeyboardCollections");

    status = WdfDeviceOpenRegistryKey(Device,
                                      PLUGPLAY_REGKEY_DEVICE,
                                      KEY_READ,
                                      WDF_NO_OBJECT_ATTRIBUTES,
                                      &key);
    if (!NT_SUCCESS(status)) {
        return FALSE;
    }

    status = WdfRegistryQueryULong(key, &valueName, &value);
    WdfRegistryClose(key);

    if (!NT_SUCCESS(status)) {
        return FALSE;
    }

    return (value != 0) ? TRUE : FALSE;
}

uint64_t IpegaNowMs(VOID)
{
    return (uint64_t)(KeQueryInterruptTime() / 10000ULL);
}

/*
 * Envia o estado mais recente se (e somente se) o VHF avisou que está pronto.
 * Chamado pelas threads de leitura, pelo timer e pelo callback de readiness.
 */
VOID IpegaSubmitLatest(POPENIPEGA_CONTEXT Ctx)
{
    KIRQL oldIrql;
    BOOLEAN send = FALSE;

    if (!Ctx || !Ctx->Vhf ||
        InterlockedCompareExchange(&Ctx->VhfStopping, 0, 0) != 0) {
        return;
    }

    /*
     * O buffer é persistente no contexto: com EvtVhfReadyForNextReadReport,
     * o VHF não acumula cópias e o relatório enviado não pode ser um buffer
     * de pilha que deixe de existir.
     */
    KeAcquireSpinLock(&Ctx->StateLock, &oldIrql);
    if (Ctx->VhfReady) {
        Ctx->VhfReady = 0;
        ipega_gamepad_build(Ctx->VhfReport, &Ctx->State);
        send = TRUE;
    }
    KeReleaseSpinLock(&Ctx->StateLock, oldIrql);

    if (send) {
        IpegaVhfSubmit(Ctx, Ctx->VhfReport, sizeof(Ctx->VhfReport));
    }
}

VOID IpegaResetState(POPENIPEGA_CONTEXT Ctx)
{
    KIRQL oldIrql;

    if (!Ctx) {
        return;
    }

    KeAcquireSpinLock(&Ctx->StateLock, &oldIrql);
    ipega_reset(&Ctx->State);
    KeReleaseSpinLock(&Ctx->StateLock, oldIrql);

    IpegaSubmitLatest(Ctx);
}

EVT_WDF_TIMER IpegaHomeTimer;

VOID IpegaHomeTimer(WDFTIMER Timer)
{
    WDFOBJECT parent = WdfTimerGetParentObject(Timer);
    POPENIPEGA_CONTEXT ctx = IpegaRootGetContext(parent);
    KIRQL oldIrql;

    if (!ctx) {
        return;
    }

    KeAcquireSpinLock(&ctx->StateLock, &oldIrql);
    (VOID)ipega_tick(&ctx->State, IpegaNowMs());
    KeReleaseSpinLock(&ctx->StateLock, oldIrql);

    /*
     * O tick a 20 Hz também drena qualquer mudança de estado que tenha
     * ocorrido enquanto o VHF não estava pronto.
     */
    IpegaSubmitLatest(ctx);
}

NTSTATUS IpegaEvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_OBJECT_ATTRIBUTES attributes;
    WDF_OBJECT_ATTRIBUTES childAttributes;
    WDFDEVICE device;
    POPENIPEGA_CONTEXT ctx;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(Driver);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, OPENIPEGA_CONTEXT);
    attributes.EvtCleanupCallback = IpegaEvtDeviceCleanup;

    status = WdfDeviceCreate(&DeviceInit, &attributes, &device);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    ctx = IpegaRootGetContext(device);
    ctx->Device = device;
    ctx->Vhf = NULL;
    ctx->HomeTimer = NULL;
    ctx->StreamsLock = NULL;
    InitializeListHead(&ctx->Streams);
    ctx->StreamCount = 0;
    ctx->HadStreams = FALSE;
    KeInitializeSpinLock(&ctx->StateLock);
    ipega_reset(&ctx->State);
    ctx->VhfReady = 0;
    ctx->VhfStopping = 0;
    ctx->Stopping = 0;
    ctx->AllowKeyboard = IpegaReadAllowKeyboard(device);

    KeInitializeEvent(&ctx->ScanStopEvent, NotificationEvent, FALSE);

    WDF_OBJECT_ATTRIBUTES_INIT(&childAttributes);
    childAttributes.ParentObject = device;

    status = WdfWaitLockCreate(&childAttributes, &ctx->StreamsLock);
    if (!NT_SUCCESS(status)) {
        ctx->StreamsLock = NULL;
        return status;
    }

    status = IpegaVhfCreate(ctx);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    {
        WDF_TIMER_CONFIG timerConfig;
        WDF_OBJECT_ATTRIBUTES timerAttributes;

        WDF_TIMER_CONFIG_INIT_PERIODIC(&timerConfig,
                                       IpegaHomeTimer,
                                       OPENIPEGA_HOME_TIMER_MS);
        WDF_OBJECT_ATTRIBUTES_INIT(&timerAttributes);
        timerAttributes.ParentObject = device;

        status = WdfTimerCreate(&timerConfig, &timerAttributes,
                                &ctx->HomeTimer);
        if (!NT_SUCCESS(status)) {
            ctx->HomeTimer = NULL;
            return status;
        }

        WdfTimerStart(ctx->HomeTimer,
                      WDF_REL_TIMEOUT_IN_MS(OPENIPEGA_HOME_TIMER_MS));
    }

    status = IpegaStartScan(ctx);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    return STATUS_SUCCESS;
}

VOID IpegaEvtDeviceCleanup(WDFOBJECT Object)
{
    POPENIPEGA_CONTEXT ctx = IpegaRootGetContext(Object);
    PIPEGA_STREAM stream;

    if (!ctx) {
        return;
    }

    InterlockedExchange(&ctx->Stopping, 1);
    KeSetEvent(&ctx->ScanStopEvent, IO_NO_INCREMENT, FALSE);

    IpegaStopScan(ctx);

    if (ctx->StreamsLock) {
        for (;;) {
            stream = NULL;

            WdfWaitLockAcquire(ctx->StreamsLock, NULL);
            if (!IsListEmpty(&ctx->Streams)) {
                PLIST_ENTRY entry = RemoveHeadList(&ctx->Streams);
                stream = CONTAINING_RECORD(entry, IPEGA_STREAM, Link);
                if (ctx->StreamCount > 0) {
                    ctx->StreamCount--;
                }
            }
            WdfWaitLockRelease(ctx->StreamsLock);

            if (!stream) {
                break;
            }

            IpegaStopStream(stream);
        }
    }

    if (ctx->HomeTimer) {
        WdfTimerStop(ctx->HomeTimer, TRUE);
        ctx->HomeTimer = NULL;
    }

    IpegaVhfDestroy(ctx);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    NTSTATUS status;

    WDF_DRIVER_CONFIG_INIT(&config, IpegaEvtDeviceAdd);

    status = WdfDriverCreate(DriverObject,
                             RegistryPath,
                             WDF_NO_OBJECT_ATTRIBUTES,
                             &config,
                             WDF_NO_HANDLE);
    return status;
}
