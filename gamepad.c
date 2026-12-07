#include "gamepad.h"

const uint8_t ipega_gamepad_report_descriptor[] = {
    /* Game Pad, coleção aplicação. */
    0x05, 0x01,             /* Usage Page (Generic Desktop) */
    0x09, 0x05,             /* Usage (Game Pad) */
    0xA1, 0x01,             /* Collection (Application) */

    /* 16 botões. */
    0x05, 0x09,             /*   Usage Page (Button) */
    0x19, 0x01,             /*   Usage Minimum (Button 1) */
    0x29, 0x10,             /*   Usage Maximum (Button 16) */
    0x15, 0x00,             /*   Logical Minimum (0) */
    0x25, 0x01,             /*   Logical Maximum (1) */
    0x75, 0x01,             /*   Report Size (1) */
    0x95, 0x10,             /*   Report Count (16) */
    0x81, 0x02,             /*   Input (Data,Var,Abs) */

    /* Hat switch + padding. 0x0F é usado como neutro fora da faixa 0-7. */
    0x05, 0x01,             /*   Usage Page (Generic Desktop) */
    0x09, 0x39,             /*   Usage (Hat switch) */
    0x15, 0x00,             /*   Logical Minimum (0) */
    0x25, 0x07,             /*   Logical Maximum (7) */
    0x35, 0x00,             /*   Physical Minimum (0) */
    0x46, 0x3B, 0x01,       /*   Physical Maximum (315) */
    0x65, 0x14,             /*   Unit (Eng Rot: Degree) */
    0x75, 0x04,             /*   Report Size (4) */
    0x95, 0x01,             /*   Report Count (1) */
    0x81, 0x42,             /*   Input (Data,Var,Abs,Null State) */
    0x75, 0x04,             /*   Report Size (4) */
    0x95, 0x01,             /*   Report Count (1) */
    0x81, 0x03,             /*   Input (Const,Var,Abs) padding */

    /* Eixos dos sticks. */
    0x09, 0x30,             /*   Usage (X) */
    0x09, 0x31,             /*   Usage (Y) */
    0x09, 0x33,             /*   Usage (Rx) */
    0x09, 0x34,             /*   Usage (Ry) */
    0x15, 0x00,             /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00,       /*   Logical Maximum (255) */
    0x75, 0x08,             /*   Report Size (8) */
    0x95, 0x04,             /*   Report Count (4) */
    0x81, 0x02,             /*   Input (Data,Var,Abs) */

    /* Gatilhos analógicos. */
    0x09, 0x32,             /*   Usage (Z) - gatilho esquerdo */
    0x09, 0x35,             /*   Usage (Rz) - gatilho direito */
    0x15, 0x00,             /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00,       /*   Logical Maximum (255) */
    0x75, 0x08,             /*   Report Size (8) */
    0x95, 0x02,             /*   Report Count (2) */
    0x81, 0x02,             /*   Input (Data,Var,Abs) */

    0xC0,                   /* End Collection (Application) */
};

const unsigned int ipega_gamepad_report_descriptor_length =
    (unsigned int)sizeof(ipega_gamepad_report_descriptor);

static uint16_t ipega_gamepad_buttons(uint16_t raw)
{
    uint16_t out = 0;

    if (raw & IPEGA_BTN_A)      out |= IPEGA_GP_BUTTON_A;
    if (raw & IPEGA_BTN_B)      out |= IPEGA_GP_BUTTON_B;
    if (raw & IPEGA_BTN_X)      out |= IPEGA_GP_BUTTON_X;
    if (raw & IPEGA_BTN_Y)      out |= IPEGA_GP_BUTTON_Y;
    if (raw & IPEGA_BTN_LB)     out |= IPEGA_GP_BUTTON_LB;
    if (raw & IPEGA_BTN_RB)     out |= IPEGA_GP_BUTTON_RB;
    if (raw & IPEGA_BTN_SELECT) out |= IPEGA_GP_BUTTON_SELECT;
    if (raw & IPEGA_BTN_START)  out |= IPEGA_GP_BUTTON_START;
    if (raw & IPEGA_BTN_L3)     out |= IPEGA_GP_BUTTON_L3;
    if (raw & IPEGA_BTN_R3)     out |= IPEGA_GP_BUTTON_R3;

    return out;
}

void ipega_gamepad_neutral(uint8_t out[IPEGA_GAMEPAD_REPORT_SIZE])
{
    unsigned int i;

    for (i = 0; i < IPEGA_GAMEPAD_REPORT_SIZE; i++) {
        out[i] = 0;
    }

    out[2] = 0x0F;  /* hat neutro */
    out[3] = 128;   /* X  */
    out[4] = 128;   /* Y  */
    out[5] = 128;   /* Rx */
    out[6] = 128;   /* Ry */
}

void ipega_gamepad_build(uint8_t out[IPEGA_GAMEPAD_REPORT_SIZE],
                         const Ipega *state)
{
    uint16_t buttons;

    if (!out) {
        return;
    }

    if (!state) {
        ipega_gamepad_neutral(out);
        return;
    }

    buttons = ipega_gamepad_buttons(state->buttons);
    if (state->home) {
        buttons |= IPEGA_GP_BUTTON_HOME;
    }

    out[0] = (uint8_t)(buttons & 0xFFu);
    out[1] = (uint8_t)((buttons >> 8) & 0xFFu);
    out[2] = (state->hat < 8u) ? state->hat : 0x0Fu;
    out[3] = state->lx;
    out[4] = state->ly;
    out[5] = state->rx;
    out[6] = state->ry;
    out[7] = state->lt;
    out[8] = state->rt;
}
