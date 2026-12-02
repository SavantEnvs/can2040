// Known-answer functional test of can2040 (the mayhem/test.sh oracle), on the simulated PIO.
// Frames are encoded here independently of can2040 (CRC-15, bit stuffing, CAN 2.0A/B layout) and
// played on the rx line; the driver must deliver exactly the encoded message. Transmits must put
// the same stuffed bits into the tx fifo, and a looped-back transmit must be confirmed.
// Prints "ok <n> <name>" / "not ok <n> <name>" per check; test.sh counts them.
#include <stdio.h>
#include <string.h>
#include "can2040_sim.h"

static struct can2040 cd;
static int ntest, nfail;
static struct can2040_msg last_rx, last_tx;
static int rx_count, tx_count, err_count;

static void cb(struct can2040 *c, uint32_t notify, struct can2040_msg *msg)
{
    (void)c;
    if (notify & CAN2040_NOTIFY_RX) { rx_count++; last_rx = *msg; }
    if (notify & CAN2040_NOTIFY_TX) { tx_count++; last_tx = *msg; }
    if (notify & CAN2040_NOTIFY_ERROR) err_count++;
}

static void check(int cond, const char *name)
{
    ntest++;
    if (!cond) nfail++;
    printf("%sok %d %s\n", cond ? "" : "not ", ntest, name);
}

// --- independent CAN frame encoder ---
static uint8_t raw[256]; static int nraw;     // unstuffed SOF..CRC
static uint8_t line[512]; static int nline;   // stuffed SOF..CRC delimiter

static void put(uint32_t v, int n) { while (n--) raw[nraw++] = (v >> n) & 1; }

static void encode(const struct can2040_msg *m)
{
    nraw = 0;
    int rtr = !!(m->id & CAN2040_ID_RTR), len = rtr ? 0 : (m->dlc > 8 ? 8 : m->dlc);
    put(0, 1); // SOF
    if (m->id & CAN2040_ID_EFF) {
        uint32_t id = m->id & 0x1fffffff;
        put(id >> 18, 11); put(1, 1); put(1, 1); put(id & 0x3ffff, 18);
        put(rtr, 1); put(0, 2);
    } else {
        put(m->id & 0x7ff, 11); put(rtr, 1); put(0, 2);
    }
    put(m->dlc, 4);
    for (int i = 0; i < len; i++) put(m->data[i], 8);
    uint32_t crc = 0;
    for (int i = 0; i < nraw; i++) {
        uint32_t nxt = raw[i] ^ ((crc >> 14) & 1);
        crc = (crc << 1) & 0x7fff;
        if (nxt) crc ^= 0x4599;
    }
    put(crc, 15);
    nline = 0;
    int run = 0, prev = -1;
    for (int i = 0; i < nraw; i++) {
        line[nline++] = raw[i];
        run = raw[i] == prev ? run + 1 : 1;
        prev = raw[i];
        if (run == 5) { line[nline++] = !prev; prev = !prev; run = 1; }
    }
    line[nline++] = 1; // CRC delimiter
}

static void send_frame(int flip)
{
    sim_line_bits(&cd, 0x7ff, 11); // bus idle
    for (int i = 0; i < nline; i++)
        sim_line_bits(&cd, line[i] ^ (i == flip), 1);
    sim_line_bits(&cd, 0, 1);       // ack slot (another node acks)
    sim_line_bits(&cd, 0x7ff, 11);  // ack delimiter, EOF, IFS
    sim_line_flush(&cd);
}

static void start(void)
{
    sim_reset();
    can2040_setup(&cd, 0);
    can2040_callback_config(&cd, cb);
    can2040_start(&cd, 125000000, 500000, 4, 5);
    rx_count = tx_count = err_count = 0;
    memset(&last_rx, 0, sizeof(last_rx));
    memset(&last_tx, 0, sizeof(last_tx));
}

static int same(const struct can2040_msg *a, const struct can2040_msg *b)
{
    return a->id == b->id && a->dlc == b->dlc && a->data32[0] == b->data32[0]
        && a->data32[1] == b->data32[1];
}

static void rx_case(const char *name, uint32_t id, uint32_t dlc, const char *data)
{
    struct can2040_msg m = {0};
    m.id = id; m.dlc = dlc;
    if (!(id & CAN2040_ID_RTR)) memcpy(m.data, data, dlc > 8 ? 8 : dlc);
    start();
    encode(&m);
    send_frame(-1);
    char buf[96];
    snprintf(buf, sizeof(buf), "rx %s", name);
    check(rx_count == 1 && same(&last_rx, &m), buf);
}

int main(void)
{
    rx_case("standard id=0x123 dlc=2", 0x123, 2, "\xde\xad");
    rx_case("standard id=0x7ff dlc=8", 0x7ff, 8, "\x01\x02\x03\x04\x05\x06\x07\x08");
    rx_case("standard dlc=0", 0x000, 0, "");
    rx_case("standard rtr dlc=4", 0x456 | CAN2040_ID_RTR, 4, "");
    rx_case("extended id=0x1abcdef dlc=8", 0x1abcdef | CAN2040_ID_EFF, 8, "\xff\x00\xff\x00\x55\xaa\x0f\xf0");
    rx_case("extended id=0x0 dlc=1", CAN2040_ID_EFF, 1, "\x00");

    // corrupted CRC: no delivery, counted as parse error
    {
        struct can2040_msg m = {0x321, 3, {{1, 2, 3}}};
        start(); encode(&m); send_frame(nline - 4);
        struct can2040_stats st; can2040_get_statistics(&cd, &st);
        check(rx_count == 0 && st.parse_error >= 1 && st.rx_total == 0, "rx corrupted crc rejected");
    }
    // two frames back to back, stats
    {
        struct can2040_msg a = {0x10, 1, {{0xaa}}}, b = {0x20 | CAN2040_ID_EFF, 2, {{0xbb, 0xcc}}};
        start(); encode(&a); send_frame(-1); encode(&b); send_frame(-1);
        struct can2040_stats st; can2040_get_statistics(&cd, &st);
        check(rx_count == 2 && same(&last_rx, &b) && st.rx_total == 2 && st.parse_error == 0,
              "rx two frames + statistics");
    }
    // long idle (PIO sync counter overflow handling) then a frame still parses
    {
        struct can2040_msg m = {0x5a5, 4, {{9, 8, 7, 6}}};
        start();
        for (int i = 0; i < 64; i++) sim_rx_word(&cd, 0x3ff);
        encode(&m); send_frame(-1);
        check(rx_count == 1 && same(&last_rx, &m), "rx after long idle");
    }
    // transmit: stuffed bits pushed to the tx fifo match the independent encoding
    for (int ext = 0; ext < 2; ext++) {
        struct can2040_msg m = {ext ? (0x1234567 | CAN2040_ID_EFF) : 0x0f0, 5, {{0x11, 0x22, 0x33, 0x44, 0x55}}};
        start();
        int r = can2040_transmit(&cd, &m);
        sim_irq(&cd, SIM_TXPENDING);
        uint32_t w[SIM_TXQ_DEPTH];
        int nw = sim_tx_frame_words(&cd, w, SIM_TXQ_DEPTH);
        encode(&m);
        int ok = r == 0 && nw == (nline + 31) / 32;
        for (int i = 0; ok && i < nw * 32; i++) {
            int bit = (w[i / 32] >> (31 - i % 32)) & 1;
            ok = bit == (i < nline ? line[i] : 1);
        }
        check(ok, ext ? "tx extended frame bits" : "tx standard frame bits");

        // loop the transmitted bits back: the driver must confirm its own transmit
        send_frame(-1);
        sim_irq(&cd, SIM_MATCHED);
        struct can2040_stats st; can2040_get_statistics(&cd, &st);
        check(tx_count == 1 && rx_count == 0 && same(&last_tx, &m) && st.tx_total == 1
              && st.tx_attempt == 1, ext ? "tx extended loopback confirmed" : "tx standard loopback confirmed");
    }
    // monitor mode (gpio_tx = -1): transmit refused
    {
        struct can2040_msg m = {0x1, 0, {{0}}};
        sim_reset(); can2040_setup(&cd, 1); can2040_callback_config(&cd, cb);
        can2040_start(&cd, 125000000, 500000, 4, -1);
        check(!can2040_check_transmit(&cd) && can2040_transmit(&cd, &m) == -1, "monitor mode refuses transmit");
    }
    printf("selftest: %d tests, %d failed\n", ntest, nfail);
    return nfail != 0;
}
