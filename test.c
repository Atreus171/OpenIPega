/*
 * Testes sintéticos do decodificador e do relatório virtual do OpenIPega.
 * Não substituem validação com hardware real.
 */
#include "decoder.h"
#include "gamepad.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static void test_reset(void)
{
    Ipega s;

    memset(&s, 0xA5, sizeof(s));
    ipega_reset(&s);

    CHECK(s.lx == 128 && s.ly == 128 && s.rx == 128 && s.ry == 128);
    CHECK(s.lt == 0 && s.rt == 0);
    CHECK(s.hat == 15);
    CHECK(s.home == 0);
    CHECK(s.buttons == 0);
    CHECK(s.home_until == 0);
    CHECK(s.reports == 0 && s.gamepad_reports == 0 && s.home_reports == 0);
}

static void test_gamepad_report(void)
{
    Ipega s;
    const uint8_t p[11] = {7, 10, 20, 30, 40, 3, 0xDB, 0x6C, 200, 100, 99};

    ipega_reset(&s);
    CHECK(ipega_decode(&s, p, sizeof(p), 1000) == 1);
    CHECK(s.lx == 10 && s.ly == 20 && s.rx == 30 && s.ry == 40);
    CHECK(s.hat == 3);
    CHECK(s.buttons == 0x6CDB);
    CHECK(s.rt == 200 && s.lt == 100);
    CHECK(s.reports == 1 && s.gamepad_reports == 1 && s.home_reports == 0);

    /* Relatório maior que o mínimo continua válido. */
    CHECK(ipega_decode(&s, p, 64, 1001) == 1);
    CHECK(s.reports == 2);
}

static void test_button_masks(void)
{
    static const struct {
        uint16_t raw;
        uint16_t gp;
    } cases[] = {
        {IPEGA_BTN_A, IPEGA_GP_BUTTON_A},
        {IPEGA_BTN_B, IPEGA_GP_BUTTON_B},
        {IPEGA_BTN_X, IPEGA_GP_BUTTON_X},
        {IPEGA_BTN_Y, IPEGA_GP_BUTTON_Y},
        {IPEGA_BTN_LB, IPEGA_GP_BUTTON_LB},
        {IPEGA_BTN_RB, IPEGA_GP_BUTTON_RB},
        {IPEGA_BTN_SELECT, IPEGA_GP_BUTTON_SELECT},
        {IPEGA_BTN_START, IPEGA_GP_BUTTON_START},
        {IPEGA_BTN_L3, IPEGA_GP_BUTTON_L3},
        {IPEGA_BTN_R3, IPEGA_GP_BUTTON_R3},
    };
    unsigned int i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        Ipega s;
        uint8_t p[11] = {7, 128, 128, 128, 128, 15, 0, 0, 0, 0, 0};
        uint8_t out[IPEGA_GAMEPAD_REPORT_SIZE];
        uint16_t buttons;

        p[6] = (uint8_t)(cases[i].raw & 0xFF);
        p[7] = (uint8_t)(cases[i].raw >> 8);

        ipega_reset(&s);
        CHECK(ipega_decode(&s, p, sizeof(p), 0) == 1);
        CHECK(s.buttons == cases[i].raw);

        ipega_gamepad_build(out, &s);
        buttons = (uint16_t)((uint16_t)out[0] | ((uint16_t)out[1] << 8));
        CHECK(buttons == cases[i].gp);
    }

    /* Bits desconhecidos são mascarados. */
    {
        Ipega s;
        uint8_t p[11] = {7, 128, 128, 128, 128, 15, 0xFF, 0xFF, 0, 0, 0};

        ipega_reset(&s);
        CHECK(ipega_decode(&s, p, sizeof(p), 0) == 1);
        CHECK(s.buttons == IPEGA_BTN_KNOWN_MASK);
    }
}

static void test_hat(void)
{
    static const uint8_t expected[8] = {
        0x01, 0x03, 0x02, 0x06, 0x04, 0x0C, 0x08, 0x09
    };
    unsigned int hat;

    for (hat = 0; hat < 8; hat++) {
        CHECK(ipega_hat_to_dpad((uint8_t)hat) == expected[hat]);
    }
    CHECK(ipega_hat_to_dpad(8) == 0);
    CHECK(ipega_hat_to_dpad(15) == 0);

    for (hat = 0; hat < 16; hat++) {
        Ipega s;
        uint8_t p[11] = {7, 128, 128, 128, 128, 0, 0, 0, 0, 0, 0};
        uint8_t out[IPEGA_GAMEPAD_REPORT_SIZE];

        p[5] = (uint8_t)hat;
        ipega_reset(&s);
        CHECK(ipega_decode(&s, p, sizeof(p), 0) == 1);

        if (hat < 8) {
            CHECK(s.hat == hat);
        } else {
            CHECK(s.hat == 15);
        }

        ipega_gamepad_build(out, &s);
        CHECK(out[2] == ((hat < 8) ? hat : 15));
    }
}

static void test_truncated_and_unknown(void)
{
    Ipega s;
    uint8_t p[11] = {7, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    unsigned int len;

    ipega_reset(&s);
    for (len = 0; len < IPEGA_GAMEPAD_REPORT_LEN; len++) {
        CHECK(ipega_decode(&s, p, len, 0) == 0);
        CHECK(s.lx == 128 && s.buttons == 0 && s.hat == 15);
    }

    p[0] = 2;
    CHECK(ipega_decode(&s, p, 1, 0) == 0);
    CHECK(s.home == 0);

    p[0] = 9;
    CHECK(ipega_decode(&s, p, sizeof(p), 0) == 0);

    CHECK(ipega_decode(NULL, p, sizeof(p), 0) == 0);
    CHECK(ipega_decode(&s, NULL, sizeof(p), 0) == 0);
    CHECK(ipega_decode(&s, p, 0, 0) == 0);
    CHECK(ipega_tick(NULL, 0) == 0);
    CHECK(ipega_hat_to_dpad(15) == 0);
}

static void test_home(void)
{
    Ipega s;
    uint8_t press[2] = {2, 0x80};
    uint8_t release[2] = {2, 0x00};
    uint8_t pad[11] = {7, 128, 128, 128, 128, 15, 0, 0, 0, 0, 0};

    ipega_reset(&s);

    CHECK(ipega_decode(&s, press, sizeof(press), 1000) == 1);
    CHECK(s.home == 1);
    CHECK(s.home_until == 1300);
    CHECK(ipega_decode(&s, pad, sizeof(pad), 1100) == 1);
    CHECK(s.home == 1);
    CHECK(ipega_tick(&s, 1299) == 0);
    CHECK(s.home == 1);
    CHECK(ipega_tick(&s, 1300) == 1);
    CHECK(s.home == 0);
    CHECK(s.home_until == 0);

    /* Soltura explícita. */
    CHECK(ipega_decode(&s, press, sizeof(press), 2000) == 1);
    CHECK(s.home == 1);
    CHECK(ipega_decode(&s, release, sizeof(release), 2100) == 1);
    CHECK(s.home == 0);
    CHECK(s.home_until == 0);

    /* Repetição do press renova o deadline. */
    CHECK(ipega_decode(&s, press, sizeof(press), 3000) == 1);
    CHECK(ipega_decode(&s, press, sizeof(press), 3200) == 1);
    CHECK(s.home_until == 3500);
    CHECK(ipega_tick(&s, 3499) == 0);
    CHECK(ipega_tick(&s, 3500) == 1);

    /* Home nunca fica preso após reset. */
    CHECK(ipega_decode(&s, press, sizeof(press), 4000) == 1);
    ipega_reset(&s);
    CHECK(s.home == 0 && s.home_until == 0);
    CHECK(ipega_tick(&s, 999999) == 0);
}

static void test_virtual_report(void)
{
    Ipega s;
    uint8_t out[IPEGA_GAMEPAD_REPORT_SIZE];
    uint8_t p[11] = {7, 5, 6, 7, 8, 2, 0xDB, 0x6C, 9, 10, 0};
    uint8_t home[2] = {2, 0x80};

    ipega_reset(&s);
    ipega_gamepad_neutral(out);
    CHECK(out[2] == 0x0F);
    CHECK(out[3] == 128 && out[4] == 128 && out[5] == 128 && out[6] == 128);
    CHECK(out[0] == 0 && out[1] == 0 && out[7] == 0 && out[8] == 0);

    CHECK(ipega_decode(&s, p, sizeof(p), 0) == 1);
    CHECK(ipega_decode(&s, home, sizeof(home), 10) == 1);
    ipega_gamepad_build(out, &s);
    CHECK(out[0] == 0xFF);
    CHECK(out[1] == 0x07); /* A..R3 + Home */
    CHECK(out[2] == 2);
    CHECK(out[3] == 5 && out[4] == 6 && out[5] == 7 && out[6] == 8);
    CHECK(out[7] == 10 && out[8] == 9);

    /* Sem estado, o relatório é neutro. */
    ipega_gamepad_build(out, NULL);
    CHECK(out[2] == 0x0F);
    CHECK(out[3] == 128 && out[4] == 128);
}

/*
 * Verifica o descritor: soma dos bits de entrada deve ser 72 (9 bytes),
 * sem Report ID, uma única coleção de aplicação.
 */
static void test_descriptor(void)
{
    const uint8_t *d = ipega_gamepad_report_descriptor;
    unsigned int len = ipega_gamepad_report_descriptor_length;
    unsigned int i = 0;
    unsigned int bits = 0;
    unsigned int input_items = 0;
    unsigned int report_ids = 0;
    unsigned int app_collections = 0;
    unsigned int end_collections = 0;
    unsigned int report_size = 0;
    unsigned int report_count = 0;

    CHECK(len >= 8);
    CHECK(d[0] == 0x05 && d[1] == 0x01);
    CHECK(d[2] == 0x09 && d[3] == 0x05);
    CHECK(d[4] == 0xA1 && d[5] == 0x01);
    CHECK(d[len - 1] == 0xC0);

    while (i < len) {
        uint8_t prefix = d[i++];
        unsigned int size = prefix & 0x03u;
        unsigned int type = (prefix >> 2) & 0x03u;
        unsigned int tag = (prefix >> 4) & 0x0Fu;
        uint32_t value = 0;
        unsigned int b;

        if (size == 3) {
            size = 4;
        }
        if (i + size > len) {
            CHECK(0);
            return;
        }
        for (b = 0; b < size; b++) {
            value |= (uint32_t)d[i + b] << (8 * b);
        }
        i += size;

        if (type == 1) { /* Global */
            if (tag == 0x07) report_size = value;   /* Report Size */
            if (tag == 0x09) report_count = value;  /* Report Count */
            if (tag == 0x08) report_ids++;          /* Report ID */
        } else if (type == 0) { /* Main */
            if (tag == 0x08) { /* Input */
                bits += report_size * report_count;
                input_items++;
            } else if (tag == 0x0A) { /* Collection */
                if (value == 0x01) app_collections++;
            } else if (tag == 0x0C) { /* End Collection */
                end_collections++;
            }
        }
    }

    CHECK(bits == 72);
    CHECK(input_items == 5); /* botões, hat, padding, 4 eixos, 2 gatilhos */
    CHECK(report_ids == 0);
    CHECK(app_collections == 1);
    CHECK(end_collections == 1);
}

int main(void)
{
    test_reset();
    test_gamepad_report();
    test_button_masks();
    test_hat();
    test_truncated_and_unknown();
    test_home();
    test_virtual_report();
    test_descriptor();

    if (failures != 0) {
        printf("%d teste(s) falharam.\n", failures);
        return 1;
    }

    printf("Todos os testes sintéticos passaram.\n");
    return 0;
}
