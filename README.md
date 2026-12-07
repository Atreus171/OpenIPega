# OpenIPega

Driver Windows 10/11 x64, de código aberto, para o gamepad Bluetooth
**iPega PG-9021**. O objetivo é que o Windows enxergue o controle como um
gamepad HID nativo (DirectInput), com analógicos, gatilhos, D-pad e Home, sem
um aplicativo em segundo plano.

> **Estado real:** o driver compila, o INF foi validado e os testes sintéticos
> passam. Ele **ainda não foi instalado nem testado com o controle físico**
> nesta máquina. Leia `STATUS.md` antes de qualquer coisa.

## O que está pronto

- Decodificador portátil do protocolo do PG-9021 (`decoder.c`/`decoder.h`).
- Descritor e montagem do gamepad virtual HID de 9 bytes
  (`gamepad.c`/`gamepad.h`).
- Testes automáticos (`test.c`) — todos passam.
- Diagnóstico HID somente leitura com captura explícita (`probe.c`).
- Driver KMDF + VHF (`driver/`), compilado para x64.
- INF de dispositivo raiz com `vhf` como filtro inferior.
- Ferramentas de instalação e remoção com confirmação (`tools/`).
- Scripts de build reproduzíveis.

## O que **não** está pronto

- Validação no hardware real (VID/PID, coleções, formato dos relatórios).
- Assinatura de teste/produção do pacote.
- Instalador automático (é intencional: nada é instalado sem confirmação).
- Supressão seletiva de teclas do controle.
- XInput. VHF fornece HID/DirectInput, não XInput.
- Suporte a dois controles simultâneos com estado separado.

## Arquitetura

```
Root\OpenIPega  (dispositivo raiz)
   └── OpenIPega.sys  (driver de função KMDF)
          └── vhf.sys  (filtro inferior, cria o HID virtual)
                 └── gamepad HID virtual (VID 1949 / PID 9021)
                        └── DirectInput / joy.cpl
```

Em paralelo, o driver é cliente HID em modo kernel: enumera
`GUID_DEVINTERFACE_HID`, filtra por VID/PID, abre as interfaces do PG-9021,
lê os relatórios 7 (gamepad) e 2 (Home), decodifica e envia o estado ao
gamepad virtual. Teclado e mouse do mesmo controle são ignorados por padrão.

O PID virtual (`0x9021`) é diferente dos PIDs físicos (`0x0404` Bluetooth e
`0x0402` USB) para o driver nunca abrir o próprio gamepad virtual.

## Build

Requisitos: Windows 10/11 x64, Visual Studio Build Tools com C++ e Windows SDK
10.0.26100. O WDK/SDK portátil usado neste projeto está em `tools/` (NuGet),
sem instalação de sistema.

```bat
build.cmd            :: testes sintéticos + compila o probe
build-driver.cmd     :: compila driver\out\OpenIPega.sys e copia o INF
build-tools.cmd      :: compila install/uninstall em tools\out
```

Para gerar o catálogo (o `Inf2Cat` vem do WDK portátil):

```bat
tools\wdk\pkg\c\bin\10.0.26100.0\x86\Inf2Cat.exe ^
  /driver:"%CD%\driver\out" /os:10_X64
```

O catálogo é gerado **sem assinatura**. Ele não instala em um Windows com
Secure Boot padrão.

## Diagnóstico com o controle

Conecte o PG-9021 por Bluetooth e execute:

```bat
probe.exe
probe.exe --all
```

O `probe.exe` lista as interfaces HID, VID/PID, usage page/usage, acesso,
parent/container e permite uma captura somente leitura escolhida
explicitamente. Ele não captura teclas de outros dispositivos. Envie
`interfaces.txt` (pode ocultar identificadores Bluetooth pessoais).

Se o controle não aparecer, o VID/PID pode ser diferente do hipotético. Não
trate `1949:0404`/`1949:0402` como universais: confirme no hardware.

## Instalação (somente em VM/máquina de teste)

**Não instale no computador principal sem autorização e sem um ponto de
restauração.** O pacote não está assinado. Para testar:

1. Crie um certificado de teste e confie nele na VM.
2. Ative o modo de teste:
   ```bat
   bcdedit /set testsigning on
   ```
   Reinicie.
3. Assine `driver\out\openipega.cat` com o certificado de teste:
   ```bat
   signtool sign /fd SHA256 /a /sha1 <thumbprint> ^
     /s My driver\out\openipega.cat
   ```
4. Instale com confirmação explícita, como administrador:
   ```bat
   tools\out\openipega-install.exe driver\out\OpenIPega.inf --yes
   ```
5. Abra `joy.cpl` e confira o gamepad virtual.
6. Rode `probe.exe` e verifique se o controle físico também aparece como
   gamepad (risco de duplicação).

Nenhum script ativa `testsigning`, altera BCD ou instala driver sozinho.

## Remoção / rollback

```bat
tools\out\openipega-uninstall.exe --yes
pnputil /enum-drivers
pnputil /delete-driver oemNN.inf /uninstall
```

Se você ativou o modo de teste apenas para este teste:

```bat
bcdedit /deletevalue testsigning
```

Reinicie. Em caso de problema de inicialização, use o ambiente de recuperação
do Windows. Não desative Secure Boot permanentemente.

## Limitações conhecidas

- Sem hardware, o protocolo continua sendo uma hipótese documentada.
- O driver abre todas as coleções do VID/PID que não sejam teclado/mouse.
  Duas instâncias do controle misturam entradas (estado global).
- Se o PG-9021 já expõe um gamepad que o Windows reconhece, o gamepad virtual
  pode duplicar a entrada. Isso precisa ser medido e resolvido com filtro
  seletivo específico da interface confirmada.
- O modo teclado do controle não é interpretado como analógico.
- Vibração não é implementada.
- XInput não é fornecido por VHF.

## Segurança

- Não há filtro global de teclado nem bloqueio do teclado do notebook.
- Teclado e mouse do PG-9021 são ignorados por padrão. A opção
  `AllowKeyboardCollections` (REG_DWORD, padrão 0) existe apenas para
  diagnóstico e deve ser usada com cautela.
- A supressão seletiva de teclas é uma fase separada, com fail-open e
  desativação, e não faz parte deste binário.
- Nenhuma alteração de BCD, Secure Boot ou integridade de código é feita pelos
  scripts.

## Arquivos

| Arquivo | Função |
|---|---|
| `decoder.c/.h` | Parser portátil do protocolo |
| `gamepad.c/.h` | Descritor e relatório do gamepad virtual |
| `test.c` | Testes sintéticos |
| `probe.c` | Diagnóstico/captura HID somente leitura |
| `driver/openipega.h` | Estado e protótipos do kernel |
| `driver/driver.c` | DriverEntry, PnP, timer do Home, cleanup |
| `driver/vhf.c` | Criação e envio ao HID virtual |
| `driver/hidclient.c` | Enumeração e leitura HID em modo kernel |
| `driver/OpenIPega.inf` | INF do dispositivo raiz com `LowerFilters=vhf` |
| `tools/install.c` | Cria `Root\OpenIPega` e instala o pacote |
| `tools/uninstall.c` | Remove o dispositivo raiz |
| `STATUS.md` | Resultados reais, bloqueios e próximos passos |

## Licença e atribuição

Código novo sob MIT, quando compatível. O formato do protocolo foi derivado
da contribuição de suporte ao PG-9021 no Joypad OS
(`ipega_bt.c`, MIT), de autoria do próprio usuário deste projeto. Preserve os
avisos e licenças originais ao reutilizar trechos daquela fonte.

## Aviso

Este é um driver experimental. Não distribua o `.sys`/`.cat` sem assinatura
válida. Teste em VM antes de qualquer máquina real. Resultados de hardware
devem ser registrados em `STATUS.md`, sem inventar validações.
