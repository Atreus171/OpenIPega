/*
 * OpenIPega - decodificador portátil do protocolo do iPega PG-9021.
 *
 * Este arquivo é compartilhado entre o modo usuário (testes, probe) e o
 * driver de kernel. Por isso não depende de <string.h> nem de alocação.
 *
 * Fonte do protocolo: contribuição do autor do suporte ao PG-9021 no
 * Joypad OS (MIT), com validação pendente no hardware real.
 */
#pragma once

#ifdef _KERNEL_MODE
typedef unsigned char      uint8_t;
typedef unsigned short     uint16_t;
typedef unsigned int       uint32_t;
typedef unsigned long long uint64_t;
#else
#include <stdint.h>
#endif

/* Relatório principal do gamepad. */
#define IPEGA_REPORT_ID_GAMEPAD 0x07u
#define IPEGA_GAMEPAD_REPORT_LEN 11u

/* Relatório Consumer Control (Home). */
#define IPEGA_REPORT_ID_HOME 0x02u

/* Timeout de auto-soltura do Home (a referência usa 60 relatórios ~= 300 ms). */
#define IPEGA_HOME_TIMEOUT_MS 300u

/* Bits físicos conhecidos do campo de 16 bits (bytes 6-7). */
#define IPEGA_BTN_A      0x0001u
#define IPEGA_BTN_B      0x0002u
#define IPEGA_BTN_X      0x0008u
#define IPEGA_BTN_Y      0x0010u
#define IPEGA_BTN_LB     0x0040u
#define IPEGA_BTN_RB     0x0080u
#define IPEGA_BTN_SELECT 0x0400u
#define IPEGA_BTN_START  0x0800u
#define IPEGA_BTN_L3     0x2000u
#define IPEGA_BTN_R3     0x4000u

#define IPEGA_BTN_KNOWN_MASK (IPEGA_BTN_A | IPEGA_BTN_B | IPEGA_BTN_X | \
                              IPEGA_BTN_Y | IPEGA_BTN_LB | IPEGA_BTN_RB | \
                              IPEGA_BTN_SELECT | IPEGA_BTN_START |     \
                              IPEGA_BTN_L3 | IPEGA_BTN_R3)

typedef struct {
    uint8_t  lx;       /* stick esquerdo X, 0-255, centro 128 */
    uint8_t  ly;       /* stick esquerdo Y, 0-255, centro 128 */
    uint8_t  rx;       /* stick direito X, 0-255, centro 128 */
    uint8_t  ry;       /* stick direito Y, 0-255, centro 128 */
    uint8_t  lt;       /* gatilho esquerdo analógico */
    uint8_t  rt;       /* gatilho direito analógico */
    uint8_t  hat;      /* 0-7 = N..NW; 15 = neutro */
    uint8_t  home;     /* 1 enquanto Home estiver pressionado */
    uint16_t buttons;  /* bits físicos conhecidos */
    uint64_t home_until; /* deadline de auto-soltura do Home, em ms */
    uint32_t reports;  /* relatórios reconhecidos */
    uint32_t gamepad_reports;
    uint32_t home_reports;
} Ipega;

/* Zera o estado e coloca eixos/hat no neutro. Aceita NULL. */
void ipega_reset(Ipega *state);

/*
 * Decodifica um relatório HID bruto (incluindo o Report ID).
 * Retorna 1 se o relatório foi reconhecido, 0 caso contrário.
 * Relatórios truncados ou desconhecidos não alteram o estado.
 */
int ipega_decode(Ipega *state, const uint8_t *report, unsigned int length,
                 uint64_t now_ms);

/*
 * Aplica a auto-soltura do Home. Retorna 1 se o Home foi solto agora.
 */
int ipega_tick(Ipega *state, uint64_t now_ms);

/* Converte o hat 0-7 para bits de D-pad (bit0=cima, 1=direita, 2=baixo, 3=esquerda). */
uint8_t ipega_hat_to_dpad(uint8_t hat);
