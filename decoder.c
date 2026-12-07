#include "decoder.h"

/* Sem memset: o mesmo arquivo é compilado no kernel. */
void ipega_reset(Ipega *s)
{
    if (!s) {
        return;
    }

    s->lx = 128;
    s->ly = 128;
    s->rx = 128;
    s->ry = 128;
    s->lt = 0;
    s->rt = 0;
    s->hat = 15;
    s->home = 0;
    s->buttons = 0;
    s->home_until = 0;
    s->reports = 0;
    s->gamepad_reports = 0;
    s->home_reports = 0;
}

uint8_t ipega_hat_to_dpad(uint8_t hat)
{
    static const uint8_t table[8] = {
        0x01, /* N  */
        0x03, /* NE */
        0x02, /* E  */
        0x06, /* SE */
        0x04, /* S  */
        0x0C, /* SW */
        0x08, /* W  */
        0x09  /* NW */
    };

    return (hat < 8) ? table[hat] : 0;
}

static uint64_t ipega_deadline(uint64_t now_ms)
{
    const uint64_t max = (uint64_t)-1;

    if (now_ms > (max - IPEGA_HOME_TIMEOUT_MS)) {
        return max;
    }
    return now_ms + IPEGA_HOME_TIMEOUT_MS;
}

int ipega_tick(Ipega *s, uint64_t now_ms)
{
    if (!s || !s->home) {
        return 0;
    }

    if (s->home_until != 0 && now_ms >= s->home_until) {
        s->home = 0;
        s->home_until = 0;
        return 1;
    }
    return 0;
}

int ipega_decode(Ipega *s, const uint8_t *p, unsigned int n, uint64_t now_ms)
{
    if (!s || !p || n < 1) {
        return 0;
    }

    if (p[0] == IPEGA_REPORT_ID_HOME) {
        if (n < 2) {
            return 0;
        }

        s->home = (p[1] & 0x80u) ? 1u : 0u;
        s->home_until = s->home ? ipega_deadline(now_ms) : 0;
        s->home_reports++;
        s->reports++;
        return 1;
    }

    if (p[0] == IPEGA_REPORT_ID_GAMEPAD) {
        uint16_t raw_buttons;

        if (n < IPEGA_GAMEPAD_REPORT_LEN) {
            return 0;
        }

        s->lx = p[1];
        s->ly = p[2];
        s->rx = p[3];
        s->ry = p[4];

        s->hat = (uint8_t)(p[5] & 0x0Fu);
        if (s->hat > 7u) {
            s->hat = 15u;
        }

        raw_buttons = (uint16_t)((uint16_t)p[6] | ((uint16_t)p[7] << 8));
        s->buttons = (uint16_t)(raw_buttons & IPEGA_BTN_KNOWN_MASK);

        s->rt = p[8];
        s->lt = p[9];

        /* Relatórios 7 mantêm o Home ativo, mas nunca além do deadline. */
        (void)ipega_tick(s, now_ms);

        s->gamepad_reports++;
        s->reports++;
        return 1;
    }

    return 0;
}
