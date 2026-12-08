# STATUS — OpenIPega 0.2

Atualizado em 2026-12-07. Este arquivo registra apenas o que foi realmente
compilado, executado ou verificado nesta máquina. Nada aqui foi validado com o
PG-9021 físico.

## Resumo

| Item | Estado |
|---|---|
| Decodificador portátil (`decoder.c`) | Compilado e testado sinteticamente |
| Relatório/descritor virtual (`gamepad.c`) | Compilado e testado sinteticamente |
| Testes automáticos (`test.c`) | **Passaram** (`/W4 /WX /O2`) |
| Ferramenta de diagnóstico (`probe.c`) | Compilada com `/W4 /WX`; lista vazia de iPega e `--all` testado |
| Driver KMDF/VHF (`driver/*.c`) | **Compilado e ligado** para x64 (`OpenIPega.sys`) |
| INF (`driver/OpenIPega.inf`) | Validado por `Inf2Cat` (sem erros/avisos) |
| Catálogo | Gerado (`openipega.cat`), **não assinado** |
| Instalador/removedor | Compilados; **não executados** |
| Instalação no Windows | **Não realizada** (requer autorização e assinatura de teste) |
| Validação com hardware | Enumeração confirmada; captura de movimento pendente |
| Validação em `joy.cpl`/DirectInput/Steam | Não realizada |
| XInput | Não implementado (VHF sozinho não fornece XInput) |
| Supressão de teclas | Não implementada nesta fase (por decisão de segurança) |

## Primeira enumeração real do PG-9021

Em 2026-12-08, com o controle conectado por Bluetooth, `probe.exe --all`
confirmou:

- VID `0x1949`, PID `0x0402`, produto `GamePad`, fabricante `ZhiXu Tech.`;
- mesmo container com as coleções de teclado, Consumer Control, mouse e
  gamepad;
- coleção gamepad no índice `[17]`, Usage Page `0x01`, Usage `0x05`;
- Report ID `7`, relatório de entrada de 11 bytes, acesso de leitura permitido;
- coleção Consumer Control no índice `[15]`, Usage `0x0C:0x01`;
- coleção teclado no índice `[14]` e mouse no índice `[16]`.

O descritor real da coleção gamepad confirma os quatro eixos, hat e dois
campos adicionais de 8 bits, mas os dois últimos aparecem como usages de
vendor (`0xC5`/`0xC4`), não como Z/Rz. O decoder continua usando os bytes
`[8]`/`[9]` conforme a referência do Joypad OS; ainda falta capturar relatórios
movendo o controle para confirmar esses campos.

As tentativas de captura da coleção gamepad ficaram sem linhas de relatório
porque o controle estava parado durante a janela de captura. Isso não é
considerado validação de valores. Nenhuma coleção de teclado foi capturada.

Posteriormente, uma captura ativa da coleção `[17]` confirmou relatórios
reais, sem registrar o arquivo bruto no repositório por conter identificadores
do dispositivo:

- relatórios sempre com `len=11` e `Report ID 7`;
- quatro analógicos variaram de 0 a 255, com centro observado em 128;
- hat produziu valores neutro `15` e direções `0`/`1`/`2`/`4`/`6`;
- botões A, B, X, Y, LB, RB, Select, Start, L3 e R3 foram observados;
- byte 8 variou como RT e byte 9 como LT, conforme o decoder;
- os bytes finais e a ordem dos campos coincidem com a referência do
  Joypad OS.

Essa foi a primeira validação real do formato gamepad do PG-9021.

A captura seguinte confirmou também o Home:

```
len=3: 02 80 00  -> Home pressionado
len=3: 02 00 00  -> Home solto
```

Isso confirma Report ID `2`, byte 1 bit `0x80`, e o comprimento real de três
bytes. O decoder e o timeout de segurança de 300 ms correspondem a esse
formato.

## Ambiente verificado

- Windows x64; Visual Studio Build Tools 2022, `cl` 19.44.
- WDK/SDK portáteis (NuGet) baixados em `tools/` e extraídos localmente.
- SDK do Windows instalado fornece `shared\hidclass.h` e `shared\vhf.h`.
- O WDK portátil não possui `vhf.h`/`hidclass.h` em `shared`; o build mistura
  os includes `km`/`wdf` do WDK portátil com `shared`/`ucrt` do SDK instalado.
- Não foi instalado nenhum componente de sistema, não foi alterado BCD,
  Secure Boot, integridade de código ou política de assinatura.

## Comandos reproduzíveis

```bat
build.cmd                :: testes + probe (modo usuário)
build-driver.cmd         :: driver\out\OpenIPega.sys + INF copiado
build-tools.cmd          :: tools\out\openipega-install.exe / -uninstall.exe
```

Build do driver (resumo do que `build-driver.cmd` faz):

```
cl /c /kernel /W4 /O2 /GS /wd4324 /DINITGUID ...
link /DRIVER /SUBSYSTEM:NATIVE /ENTRY:FxDriverEntry /NODEFAULTLIB ...
     wdfdriverentry.lib wdfldr.lib vhfkm.lib ntoskrnl.lib hal.lib wdm.lib
     BufferOverflowK.lib libcntpr.lib
```

Resultado observado:

```
Build concluido: driver\out\OpenIPega.sys
```

Verificações no binário (`dumpbin /headers` e `/imports`):

- PE x64, subsistema Native, entry point válido.
- Importa `WDFLDR.SYS`, `ntoskrnl.exe` e as rotinas VHF via `vhfkm.lib`.
- Importa `ZwCreateFile`, `ZwReadFile`, `ZwCancelIoFileEx`,
  `IoGetDeviceInterfaces`, `IoGetDeviceInterfacePropertyData`.
- `IoFreeDeviceInterfaceList` **não existe** no kernel; o código usa
  `ExFreePool` para liberar a lista, conforme a documentação.

## Testes sintéticos

Compilação e execução:

```
cl /nologo /W4 /WX /O2 /TC decoder.c gamepad.c test.c
```

Saída real:

```
Todos os testes sintéticos passaram.
```

Cobertura atual: reset, todos os botões conhecidos, máscara desconhecida,
todos os 8 hats + neutro, relatório truncado, relatório desconhecido, tamanho
maior que o mínimo, timeout/auto-soltura do Home, reset, relatório virtual e
leitura do descritor HID.

## Diagnóstico executado

`probe.exe` (somente leitura) rodou nesta máquina sem o PG-9021:

```
Nenhuma interface HID encontrada com o filtro atual.
Conecte o PG-9021 e rode novamente, ou use --all.
```

`probe.exe --all` enumerou os HID presentes (mouse/touchpad do notebook,
por exemplo) e imprimiu VID/PID, hardware IDs, parent/container, usage e
capacidades. Isso confirma que a enumeração funciona, mas **não** confirma o
controle. Nenhum dispositivo iPega foi encontrado.

Durante a revisão foi corrigido um bug real: `--all` era ignorado pelo filtro
e o programa dizia "nenhuma interface". Agora `--all` retorna todas as
interfaces HID. O `build.cmd` também passou a compilar `gamepad.c` (antes o
link dos testes falharia).

## Correções de robustez no driver

- Relatório enviado ao VHF agora usa buffer persistente no contexto
  (`VhfReport`), porque com `EvtVhfReadyForNextReadReport` o VHF não acumula
  cópias.
- Flag `VhfStopping` impede novas chamadas a `VhfReadReportSubmit` durante
  `VhfDelete`, evitando corrida no unload.
- Falha rara de `ObReferenceObjectByHandle` agora espera a thread pelo handle
  antes de liberar a estrutura, em vez de vazar memória.
- Corrigido um erro importante na leitura HID: `ZwReadFile` exige um **HANDLE**
  de evento, não o endereço de uma estrutura `KEVENT`. O stream agora cria um
  evento de kernel real com `ZwCreateEvent`, referencia seu objeto para as
  esperas do kernel e libera handle/objeto em todos os caminhos de erro.
- Depois dessa correção, `build-all.cmd` passou novamente sem warnings do
  compilador, os testes passaram e `Inf2Cat` não encontrou erros ou avisos.
- Corrigido o instalador para registrar `Root\OpenIPega` como `REG_MULTI_SZ`
  válido, com os dois terminadores nulos exigidos pelo SetupAPI.
- Corrigido também o caminho raro em que a referência da thread de varredura
  falha: agora o handle é sinalizado, aguardado e fechado antes de retornar,
  evitando que a thread use o contexto depois do cleanup.
- A análise estática do MSVC apontou e foi corrigida a anotação do callback
  VHF; `IpegaVhfReady` agora usa `EVT_VHF_READY_FOR_NEXT_READ_REPORT`.
  Depois da correção, não restaram avisos do código do projeto na análise
  filtrada; os avisos restantes pertencem às anotações internas do WDK
  portátil.

## O que o driver faz

1. É um driver de função KMDF para o dispositivo raiz `Root\OpenIPega`.
2. `vhf.sys` é filtro inferior (`LowerFilters=vhf` no INF).
3. `VhfCreate`/`VhfStart` criam um gamepad HID virtual (VID `0x1949`,
   PID virtual `0x9021`, distinto dos PIDs físicos `0x0404`/`0x0402`).
4. Uma thread de enumeração varre `GUID_DEVINTERFACE_HID` a cada 2 s, filtra
   por VID/PID via propriedades da interface e ignora teclado/mouse por padrão.
5. Para cada interface aceita, abre o symbolic link com `ZwCreateFile` e lê
   relatórios assíncronos com `ZwReadFile` + evento, cancelando com
   `ZwCancelIoFileEx` na parada.
6. `ipega_decode` interpreta os relatórios 7 (gamepad) e 2 (Home); o estado é
   protegido por spinlock; `ipega_gamepad_build` gera 9 bytes enviados por
   `VhfReadReportSubmit`.
7. O callback `EvtVhfReadyForNextReadReport` evita acúmulo de relatórios: só
   há um envio pendente por vez; o estado mais recente é enviado quando o VHF
   pede o próximo.
8. Timer de 20 Hz aplica o timeout do Home (300 ms) e drena mudanças.
9. Ao sumir todas as interfaces, o estado é neutralizado. No unload, threads,
   handles, timer e VHF são finalizados.

## Decisões de segurança

- Nenhum filtro global de teclado/HIDClass foi instalado.
- Teclado e mouse físicos não são tocados.
- Coleções de teclado/mouse do PG-9021 são ignoradas por padrão
  (`AllowKeyboardCollections=0`).
- A supressão seletiva de teclas do controle é fase separada e **não** está
  neste binário.
- O driver é instalado apenas em dispositivo raiz criado por script; não há
  instalação automática.
- `install.exe` e `uninstall.exe` exigem `--yes` e privilégio de administrador.
- O catálogo gerado está sem assinatura. Não distribuir assim.

## Bloqueios reais

1. **Sem hardware.** Não há PG-9021 conectado nesta máquina. Não foi possível:
   confirmar VID/PID, descobrir quais coleções existem, capturar relatórios,
   confirmar o formato do report 7, testar Home nem medir duplicação.
2. **Sem instalação.** Instalar driver experimental exige assinatura de teste
   (`testsigning`) e reinicialização. Isso altera a configuração de segurança
   do Windows e **não foi feito** sem autorização explícita.
3. **Assinatura.** Não há certificado de produção/Microsoft. O `.sys` e o
   `.cat` atuais não são aceitos por um Windows com Secure Boot padrão.
4. **Duplicação possível.** Se o PG-9021 já expõe uma coleção de gamepad que o
   Windows reconhece, o gamepad virtual pode aparecer como um segundo
   controle. Isso precisa ser medido com `probe.exe` e resolvido na fase de
   filtro seletivo.
5. **Múltiplos controles.** O estado é global; dois PG-9021 ao mesmo tempo
   misturam entradas. Separação por dispositivo está pendente.
6. **Kaspersky.** O antivírus desta máquina colocou alguns executáveis de teste
   recém-compilados em quarentena. Os testes foram executados em
   `%TEMP%\opencode` e passaram; builds podem desaparecer sem aviso.
7. **XInput.** Não implementado e não alegado. VHF cria HID/DirectInput, não
   XInput.

## Próximos passos (em ordem)

1. Conectar o PG-9021 e rodar `probe.exe`; salvar `interfaces.txt`.
2. Confirmar VID/PID e coleções (gamepad, consumer, teclado, mouse).
3. Capturar relatórios reais e comparar com `decoder.c`; corrigir se preciso.
4. Testar o gamepad virtual em VM com `testsigning` e certificado de teste.
5. Medir duplicação em `joy.cpl`; se houver, projetar filtro específico da
   interface confirmada (fail-open, desativável).
6. Separar estado por dispositivo e tratar suspensão/reconexão.
7. Avaliar XInput como backend opcional separado (ViGEmBus), sem dependência
   obrigatória.
8. Assinatura de produção via portal Microsoft; só então distribuir.

## Rollback

Em VM ou máquina de teste:

```bat
tools\out\openipega-uninstall.exe --yes
pnputil /enum-drivers
pnputil /delete-driver oemNN.inf /uninstall
```

Depois, se `testsigning` foi ativado apenas para o teste:

```bat
bcdedit /deletevalue testsigning
```

Reinicie. Se o Windows não iniciar após uma instalação experimental, use o
menu de recuperação para restaurar um ponto de restauração ou inicializar com
"Desabilitar verificação de assinatura de driver" apenas para remover o
dispositivo. Não desative Secure Boot permanentemente.
