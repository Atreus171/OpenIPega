#include "openipega.h"

/*
 * Cria e inicia o dispositivo HID virtual. Deve ser chamado em PASSIVE_LEVEL,
 * depois de WdfDeviceCreate e com vhf.sys já presente como filtro inferior.
 */
NTSTATUS IpegaVhfCreate(POPENIPEGA_CONTEXT ctx)
{
    VHF_CONFIG config;
    NTSTATUS status;

    if (!ctx || !ctx->Device) {
        return STATUS_INVALID_PARAMETER;
    }

    VHF_CONFIG_INIT(&config,
                    WdfDeviceWdmGetDeviceObject(ctx->Device),
                    (USHORT)ipega_gamepad_report_descriptor_length,
                    (PUCHAR)ipega_gamepad_report_descriptor);

    config.VendorID = OPENIPEGA_VID;
    config.ProductID = OPENIPEGA_VIRTUAL_PID;
    config.VersionNumber = 0x0100;
    config.VhfClientContext = ctx;
    config.EvtVhfReadyForNextReadReport = IpegaVhfReady;

    status = VhfCreate(&config, &ctx->Vhf);
    if (!NT_SUCCESS(status)) {
        ctx->Vhf = NULL;
        return status;
    }

    status = VhfStart(ctx->Vhf);
    if (!NT_SUCCESS(status)) {
        VhfDelete(ctx->Vhf, TRUE);
        ctx->Vhf = NULL;
    }

    return status;
}

/*
 * VHF avisa que pode receber o próximo relatório. Guardamos o estado mais
 * recente e enviamos apenas um relatório por vez, sem acumular atraso.
 */
VOID IpegaVhfReady(PVOID VhfClientContext)
{
    POPENIPEGA_CONTEXT ctx = (POPENIPEGA_CONTEXT)VhfClientContext;
    KIRQL oldIrql;

    if (!ctx) {
        return;
    }

    KeAcquireSpinLock(&ctx->StateLock, &oldIrql);
    ctx->VhfReady = 1;
    KeReleaseSpinLock(&ctx->StateLock, oldIrql);

    IpegaSubmitLatest(ctx);
}

VOID IpegaVhfDestroy(POPENIPEGA_CONTEXT ctx)
{
    if (!ctx) {
        return;
    }

    if (ctx->Vhf) {
        /*
         * Impede que callbacks em andamento iniciem novas chamadas ao VHF
         * enquanto o dispositivo virtual é removido.
         */
        InterlockedExchange(&ctx->VhfStopping, 1);
        VhfDelete(ctx->Vhf, TRUE);
        ctx->Vhf = NULL;
    }
}

/*
 * Envia um relatório de entrada ao gamepad virtual. Pode ser chamado até
 * DISPATCH_LEVEL (é chamado pelo timer de auto-soltura do Home).
 */
VOID IpegaVhfSubmit(POPENIPEGA_CONTEXT ctx, const UCHAR *Report, ULONG Length)
{
    HID_XFER_PACKET packet;

    if (!ctx || !ctx->Vhf || !Report || Length == 0 ||
        InterlockedCompareExchange(&ctx->VhfStopping, 0, 0) != 0) {
        return;
    }

    packet.reportBuffer = (PUCHAR)Report;
    packet.reportBufferLen = Length;
    packet.reportId = 0;

    (VOID)VhfReadReportSubmit(ctx->Vhf, &packet);
}
