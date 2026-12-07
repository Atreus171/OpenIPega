#include "openipega.h"

/*
 * Cliente HID em modo kernel.
 *
 * Enumera GUID_DEVINTERFACE_HID, filtra por VID/PID do PG-9021 usando as
 * propriedades da interface (sem abrir teclados/mouse) e abre somente as
 * coleções que podem conter os relatórios 7 (gamepad) e 2 (Consumer/Home).
 *
 * O relatório lido inclui o Report ID como primeiro byte, exatamente como o
 * decodificador portátil espera.
 */

/* Declarado em ntoskrnl, mas ausente nos headers do WDK portátil. */
NTSYSAPI
NTSTATUS
NTAPI
ZwCreateEvent(
    _Out_ PHANDLE EventHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ EVENT_TYPE EventType,
    _In_ BOOLEAN InitialState
    );

NTSYSAPI
NTSTATUS
NTAPI
ZwCancelIoFileEx(
    _In_ HANDLE FileHandle,
    _In_ PIO_STATUS_BLOCK IoRequestToCancel,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock
    );

NTSYSAPI
NTSTATUS
NTAPI
ZwWaitForSingleObject(
    _In_ HANDLE Handle,
    _In_ BOOLEAN Alertable,
    _In_opt_ PLARGE_INTEGER Timeout
    );

static KSTART_ROUTINE IpegaScanThread;
static KSTART_ROUTINE IpegaReadThread;

/* ------------------------------------------------------------------ */
/* Utilidades                                                         */
/* ------------------------------------------------------------------ */

static ULONG IpegaStrLenW(PCWSTR Text)
{
    ULONG length = 0;

    if (!Text) {
        return 0;
    }
    while (Text[length]) {
        length++;
    }
    return length;
}

static BOOLEAN IpegaCopyWide(PWSTR Destination, ULONG Count, PCWSTR Source)
{
    ULONG i;

    if (!Destination || !Source || Count == 0) {
        return FALSE;
    }

    for (i = 0; i + 1 < Count && Source[i]; i++) {
        Destination[i] = Source[i];
    }
    Destination[i] = 0;

    return Source[i] == 0;
}

/*
 * IoGetDeviceInterfaces pode devolver o nome no formato Win32 (\\?\).
 * O gerenciador de objetos espera \??\ (ou \Device\...). Converte quando
 * necessário, no próprio buffer.
 */
static VOID IpegaNormalizeObjectPath(PWSTR Path)
{
    if (Path && Path[0] == L'\\' && Path[1] == L'\\' &&
        Path[2] == L'?' && Path[3] == L'\\') {
        Path[1] = L'?';
        Path[2] = L'?';
    }
}

static BOOLEAN IpegaGetUshortProperty(PUNICODE_STRING Link,
                                      const DEVPROPKEY *Key,
                                      USHORT *Value)
{
    USHORT buffer = 0;
    ULONG required = 0;
    DEVPROPTYPE type = 0;
    NTSTATUS status;

    status = IoGetDeviceInterfacePropertyData(Link, Key, 0, 0,
                                              sizeof(buffer), &buffer,
                                              &required, &type);
    if (!NT_SUCCESS(status) ||
        type != DEVPROP_TYPE_UINT16 ||
        required != sizeof(buffer)) {
        return FALSE;
    }

    *Value = buffer;
    return TRUE;
}

static BOOLEAN IpegaSamePath(PCWSTR Left, PCWSTR Right)
{
    UNICODE_STRING leftPath;
    UNICODE_STRING rightPath;

    RtlInitUnicodeString(&leftPath, Left);
    RtlInitUnicodeString(&rightPath, Right);

    return (BOOLEAN)RtlEqualUnicodeString(&leftPath, &rightPath, TRUE);
}

static BOOLEAN IpegaIsKeyboardOrMouse(USHORT UsagePage, USHORT UsageId)
{
    if (UsagePage != 0x01) {
        return FALSE;
    }

    return (UsageId == 0x01 || /* Pointer  */
            UsageId == 0x02 || /* Mouse    */
            UsageId == 0x06 || /* Keyboard */
            UsageId == 0x07);  /* Keypad   */
}

/* ------------------------------------------------------------------ */
/* Estado                                                             */
/* ------------------------------------------------------------------ */

static VOID IpegaFeedReport(POPENIPEGA_CONTEXT Ctx,
                            const UCHAR *Data,
                            ULONG Length)
{
    KIRQL oldIrql;
    BOOLEAN recognized;

    if (!Ctx || !Data || Length == 0) {
        return;
    }

    KeAcquireSpinLock(&Ctx->StateLock, &oldIrql);
    recognized = (BOOLEAN)ipega_decode(&Ctx->State, Data, Length,
                                       IpegaNowMs());
    KeReleaseSpinLock(&Ctx->StateLock, oldIrql);

    if (recognized) {
        IpegaSubmitLatest(Ctx);
    }
}

static BOOLEAN IpegaFindStream(POPENIPEGA_CONTEXT Ctx, PCWSTR Path)
{
    PLIST_ENTRY entry;
    BOOLEAN found = FALSE;

    WdfWaitLockAcquire(Ctx->StreamsLock, NULL);

    for (entry = Ctx->Streams.Flink; entry != &Ctx->Streams;
         entry = entry->Flink) {
        PIPEGA_STREAM stream = CONTAINING_RECORD(entry, IPEGA_STREAM, Link);

        if (InterlockedCompareExchange(&stream->Dead, 0, 0) != 0) {
            continue;
        }
        if (IpegaSamePath(stream->Path, Path)) {
            found = TRUE;
            break;
        }
    }

    WdfWaitLockRelease(Ctx->StreamsLock);
    return found;
}

/* ------------------------------------------------------------------ */
/* Thread de leitura                                                  */
/* ------------------------------------------------------------------ */

static VOID IpegaReadThread(PVOID Context)
{
    PIPEGA_STREAM stream = (PIPEGA_STREAM)Context;
    UCHAR buffer[OPENIPEGA_READ_BUFFER];

    for (;;) {
        NTSTATUS status;
        ULONG got;

        if (InterlockedCompareExchange(&stream->Stop, 0, 0) != 0) {
            break;
        }

        KeResetEvent(stream->ReadEvent);
        RtlZeroMemory(&stream->Iosb, sizeof(stream->Iosb));

        status = ZwReadFile(stream->Handle,
                            stream->ReadEventHandle,
                            NULL,
                            NULL,
                            &stream->Iosb,
                            buffer,
                            sizeof(buffer),
                            NULL,
                            NULL);

        if (status == STATUS_PENDING) {
            PVOID objects[2];
            NTSTATUS waitStatus;

            objects[0] = stream->ReadEvent;
            objects[1] = &stream->StopEvent;

            waitStatus = KeWaitForMultipleObjects(2, objects, WaitAny,
                                                  Executive, KernelMode,
                                                  FALSE, NULL, NULL);

            if (waitStatus == (STATUS_WAIT_0 + 1)) {
                IO_STATUS_BLOCK cancelStatus;

                (VOID)ZwCancelIoFileEx(stream->Handle, &stream->Iosb,
                                       &cancelStatus);
                (VOID)KeWaitForSingleObject(stream->ReadEvent, Executive,
                                            KernelMode, FALSE, NULL);
                break;
            }

            if (!NT_SUCCESS(waitStatus)) {
                break;
            }

            status = stream->Iosb.Status;
        }

        if (!NT_SUCCESS(status)) {
            break;
        }

        got = (ULONG)stream->Iosb.Information;
        if (got > sizeof(buffer)) {
            got = sizeof(buffer);
        }
        if (got > 0) {
            IpegaFeedReport(stream->Owner, buffer, got);
        }
    }

    /*
     * Marca como morto em qualquer saída. Se a parada partiu de
     * IpegaStopStream, o stream já foi removido da lista e a flag é inócua;
     * nos demais casos garante que a próxima varredura o recicle.
     */
    InterlockedExchange(&stream->Dead, 1);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ------------------------------------------------------------------ */
/* Abertura e remoção de streams                                      */
/* ------------------------------------------------------------------ */

static NTSTATUS IpegaOpenStream(POPENIPEGA_CONTEXT Ctx, PCWSTR Path)
{
    PIPEGA_STREAM stream;
    WCHAR openPath[OPENIPEGA_PATH_MAX];
    UNICODE_STRING objectName;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK ioStatus;
    HANDLE threadHandle = NULL;
    NTSTATUS status;

    stream = (PIPEGA_STREAM)ExAllocatePool2(POOL_FLAG_NON_PAGED,
                                            sizeof(*stream),
                                            OPENIPEGA_POOL_TAG);
    if (!stream) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(stream, sizeof(*stream));
    stream->Owner = Ctx;
    stream->ReadEventHandle = NULL;
    stream->ReadEvent = NULL;

    if (!IpegaCopyWide(stream->Path, OPENIPEGA_PATH_MAX, Path) ||
        !IpegaCopyWide(openPath, OPENIPEGA_PATH_MAX, stream->Path)) {
        ExFreePoolWithTag(stream, OPENIPEGA_POOL_TAG);
        return STATUS_BUFFER_OVERFLOW;
    }
    IpegaNormalizeObjectPath(openPath);

    KeInitializeEvent(&stream->StopEvent, NotificationEvent, FALSE);

    {
        OBJECT_ATTRIBUTES eventAttributes;

        InitializeObjectAttributes(&eventAttributes, NULL,
                                   OBJ_KERNEL_HANDLE, NULL, NULL);
        status = ZwCreateEvent(&stream->ReadEventHandle,
                               EVENT_MODIFY_STATE | SYNCHRONIZE,
                               &eventAttributes,
                               NotificationEvent,
                               FALSE);
        if (!NT_SUCCESS(status)) {
            ExFreePoolWithTag(stream, OPENIPEGA_POOL_TAG);
            return status;
        }

        status = ObReferenceObjectByHandle(stream->ReadEventHandle,
                                           EVENT_MODIFY_STATE | SYNCHRONIZE,
                                           *ExEventObjectType,
                                           KernelMode,
                                           (PVOID *)&stream->ReadEvent,
                                           NULL);
        if (!NT_SUCCESS(status)) {
            ZwClose(stream->ReadEventHandle);
            stream->ReadEventHandle = NULL;
            ExFreePoolWithTag(stream, OPENIPEGA_POOL_TAG);
            return status;
        }
    }

    RtlInitUnicodeString(&objectName, openPath);
    InitializeObjectAttributes(&attributes, &objectName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL, NULL);

    status = ZwCreateFile(&stream->Handle,
                          FILE_READ_DATA | SYNCHRONIZE,
                          &attributes,
                          &ioStatus,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE,
                          NULL,
                          0);
    if (!NT_SUCCESS(status)) {
        ObDereferenceObject(stream->ReadEvent);
        stream->ReadEvent = NULL;
        ZwClose(stream->ReadEventHandle);
        stream->ReadEventHandle = NULL;
        ExFreePoolWithTag(stream, OPENIPEGA_POOL_TAG);
        return status;
    }

    status = PsCreateSystemThread(&threadHandle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  IpegaReadThread,
                                  stream);
    if (!NT_SUCCESS(status)) {
        ObDereferenceObject(stream->ReadEvent);
        stream->ReadEvent = NULL;
        ZwClose(stream->ReadEventHandle);
        stream->ReadEventHandle = NULL;
        ZwClose(stream->Handle);
        ExFreePoolWithTag(stream, OPENIPEGA_POOL_TAG);
        return status;
    }

    status = ObReferenceObjectByHandle(threadHandle,
                                       THREAD_ALL_ACCESS,
                                       *PsThreadType,
                                       KernelMode,
                                       (PVOID *)&stream->ThreadObject,
                                       NULL);

    if (!NT_SUCCESS(status)) {
        /*
         * Sem referência ao objeto de thread, ainda é possível esperar pelo
         * handle antes de fechar e liberar a estrutura com segurança.
         */
        InterlockedExchange(&stream->Stop, 1);
        KeSetEvent(&stream->StopEvent, IO_NO_INCREMENT, FALSE);
        (VOID)ZwWaitForSingleObject(threadHandle, FALSE, NULL);
        ZwClose(threadHandle);
        ZwClose(stream->Handle);
        ObDereferenceObject(stream->ReadEvent);
        stream->ReadEvent = NULL;
        ZwClose(stream->ReadEventHandle);
        stream->ReadEventHandle = NULL;
        ExFreePoolWithTag(stream, OPENIPEGA_POOL_TAG);
        return status;
    }

    ZwClose(threadHandle);

    WdfWaitLockAcquire(Ctx->StreamsLock, NULL);
    InsertTailList(&Ctx->Streams, &stream->Link);
    Ctx->StreamCount++;
    Ctx->HadStreams = TRUE;
    WdfWaitLockRelease(Ctx->StreamsLock);

    return STATUS_SUCCESS;
}

VOID IpegaStopStream(PIPEGA_STREAM Stream)
{
    if (!Stream) {
        return;
    }

    InterlockedExchange(&Stream->Stop, 1);
    KeSetEvent(&Stream->StopEvent, IO_NO_INCREMENT, FALSE);

    if (Stream->ThreadObject) {
        (VOID)KeWaitForSingleObject(Stream->ThreadObject, Executive,
                                    KernelMode, FALSE, NULL);
        ObDereferenceObject(Stream->ThreadObject);
        Stream->ThreadObject = NULL;
    }

    if (Stream->Handle) {
        ZwClose(Stream->Handle);
        Stream->Handle = NULL;
    }

    if (Stream->ReadEvent) {
        ObDereferenceObject(Stream->ReadEvent);
        Stream->ReadEvent = NULL;
    }
    if (Stream->ReadEventHandle) {
        ZwClose(Stream->ReadEventHandle);
        Stream->ReadEventHandle = NULL;
    }

    ExFreePoolWithTag(Stream, OPENIPEGA_POOL_TAG);
}

VOID IpegaReapStreams(POPENIPEGA_CONTEXT Ctx)
{
    for (;;) {
        PIPEGA_STREAM dead = NULL;
        PLIST_ENTRY entry;

        WdfWaitLockAcquire(Ctx->StreamsLock, NULL);

        for (entry = Ctx->Streams.Flink; entry != &Ctx->Streams;
             entry = entry->Flink) {
            PIPEGA_STREAM stream =
                CONTAINING_RECORD(entry, IPEGA_STREAM, Link);

            if (InterlockedCompareExchange(&stream->Dead, 0, 0) != 0) {
                dead = stream;
                break;
            }
        }

        if (dead) {
            RemoveEntryList(&dead->Link);
            if (Ctx->StreamCount > 0) {
                Ctx->StreamCount--;
            }
        }

        WdfWaitLockRelease(Ctx->StreamsLock);

        if (!dead) {
            break;
        }

        IpegaStopStream(dead);

        if (Ctx->StreamCount == 0 && Ctx->HadStreams) {
            Ctx->HadStreams = FALSE;
            IpegaResetState(Ctx);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Enumeração                                                         */
/* ------------------------------------------------------------------ */

VOID IpegaScanOnce(POPENIPEGA_CONTEXT Ctx)
{
    PWSTR list = NULL;
    PWSTR current;
    NTSTATUS status;

    IpegaReapStreams(Ctx);

    status = IoGetDeviceInterfaces(&GUID_DEVINTERFACE_HID, NULL, 0, &list);
    if (!NT_SUCCESS(status) || !list) {
        return;
    }

    for (current = list; *current; current += IpegaStrLenW(current) + 1) {
        UNICODE_STRING link;
        USHORT vendorId = 0;
        USHORT productId = 0;
        USHORT usagePage = 0;
        USHORT usageId = 0;

        if (InterlockedCompareExchange(&Ctx->Stopping, 0, 0) != 0) {
            break;
        }

        RtlInitUnicodeString(&link, current);

        if (!IpegaGetUshortProperty(&link,
                                    &DEVPKEY_DeviceInterface_HID_VendorId,
                                    &vendorId) ||
            !IpegaGetUshortProperty(&link,
                                    &DEVPKEY_DeviceInterface_HID_ProductId,
                                    &productId)) {
            continue;
        }

        if (vendorId != OPENIPEGA_VID ||
            (productId != OPENIPEGA_PID_BT &&
             productId != OPENIPEGA_PID_USB)) {
            continue;
        }

        (VOID)IpegaGetUshortProperty(&link,
                                     &DEVPKEY_DeviceInterface_HID_UsagePage,
                                     &usagePage);
        (VOID)IpegaGetUshortProperty(&link,
                                     &DEVPKEY_DeviceInterface_HID_UsageId,
                                     &usageId);

        if (!Ctx->AllowKeyboard &&
            IpegaIsKeyboardOrMouse(usagePage, usageId)) {
            continue;
        }

        if (IpegaFindStream(Ctx, current)) {
            continue;
        }

        (VOID)IpegaOpenStream(Ctx, current);
    }

    ExFreePool(list);

    IpegaReapStreams(Ctx);
}

static VOID IpegaScanThread(PVOID Context)
{
    POPENIPEGA_CONTEXT ctx = (POPENIPEGA_CONTEXT)Context;

    for (;;) {
        LARGE_INTEGER timeout;

        if (InterlockedCompareExchange(&ctx->Stopping, 0, 0) != 0) {
            break;
        }

        IpegaScanOnce(ctx);

        if (InterlockedCompareExchange(&ctx->Stopping, 0, 0) != 0) {
            break;
        }

        timeout.QuadPart =
            -((LONGLONG)OPENIPEGA_SCAN_INTERVAL_MS * 10000LL);
        (VOID)KeWaitForSingleObject(&ctx->ScanStopEvent, Executive,
                                    KernelMode, FALSE, &timeout);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS IpegaStartScan(POPENIPEGA_CONTEXT Ctx)
{
    HANDLE threadHandle = NULL;
    NTSTATUS status;

    KeInitializeEvent(&Ctx->ScanStopEvent, NotificationEvent, FALSE);

    status = PsCreateSystemThread(&threadHandle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  IpegaScanThread,
                                  Ctx);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    status = ObReferenceObjectByHandle(threadHandle,
                                       THREAD_ALL_ACCESS,
                                       *PsThreadType,
                                       KernelMode,
                                       (PVOID *)&Ctx->ScanThreadObject,
                                       NULL);
    if (!NT_SUCCESS(status)) {
        Ctx->ScanThreadObject = NULL;
        InterlockedExchange(&Ctx->Stopping, 1);
        KeSetEvent(&Ctx->ScanStopEvent, IO_NO_INCREMENT, FALSE);
        (VOID)ZwWaitForSingleObject(threadHandle, FALSE, NULL);
        ZwClose(threadHandle);
    } else {
        ZwClose(threadHandle);
    }

    return status;
}

VOID IpegaStopScan(POPENIPEGA_CONTEXT Ctx)
{
    InterlockedExchange(&Ctx->Stopping, 1);
    KeSetEvent(&Ctx->ScanStopEvent, IO_NO_INCREMENT, FALSE);

    if (Ctx->ScanThreadObject) {
        (VOID)KeWaitForSingleObject(Ctx->ScanThreadObject, Executive,
                                    KernelMode, FALSE, NULL);
        ObDereferenceObject(Ctx->ScanThreadObject);
        Ctx->ScanThreadObject = NULL;
    }
}
