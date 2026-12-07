/*
 * OpenIPega - descritor e montagem do relatório do gamepad virtual (VHF).
 *
 * O descritor é portátil e pode ser testado no modo usuário. O layout do
 * relatório tem 9 bytes, sem Report ID:
 *
 *   [0..1] 16 botões (little-endian)
 *   [2]    hat (0-7 = N..NW, 15 = neutro) + 4 bits de padding
 *   [3]    X  (stick esquerdo X)
 *   [4]    Y  (stick esquerdo Y)
 *   [5]    Rx (stick direito X)
 *   [6]    Ry (stick direito Y)
 *   [7]    Z  (gatilho esquerdo)
 *   [8]    Rz (gatilho direito)
 */
#pragma once

#include "decoder.h"

#define IPEGA_GAMEPAD_REPORT_SIZE 9u

/* Bits do relatório virtual (não confundir com as máscaras do protocolo). */
#define IPEGA_GP_BUTTON_A      0x0001u
#define IPEGA_GP_BUTTON_B      0x0002u
#define IPEGA_GP_BUTTON_X      0x0004u
#define IPEGA_GP_BUTTON_Y      0x0008u
#define IPEGA_GP_BUTTON_LB     0x0010u
#define IPEGA_GP_BUTTON_RB     0x0020u
#define IPEGA_GP_BUTTON_SELECT 0x0040u
#define IPEGA_GP_BUTTON_START  0x0080u
#define IPEGA_GP_BUTTON_L3     0x0100u
#define IPEGA_GP_BUTTON_R3     0x0200u
#define IPEGA_GP_BUTTON_HOME   0x0400u

extern const uint8_t ipega_gamepad_report_descriptor[];
extern const unsigned int ipega_gamepad_report_descriptor_length;

/*
 * Preenche out[IPEGA_GAMEPAD_REPORT_SIZE] com o estado atual.
 * O chamador deve passar um state válido e um buffer de 9 bytes.
 */
void ipega_gamepad_build(uint8_t out[IPEGA_GAMEPAD_REPORT_SIZE],
                         const Ipega *state);

/* Relatório neutro (usado na desconexão e nos testes). */
void ipega_gamepad_neutral(uint8_t out[IPEGA_GAMEPAD_REPORT_SIZE]);
