#pragma once
#include <openssl/evp.h>

// Synthetic network side of a LoRaWAN 1.0.x session. No board credentials.
static void mic(const u1_t *key, const u1_t *data, size_t size, u1_t *dest) {
    u1_t result[16];
    size_t written;
    TEST_ASSERT_NOT_NULL(EVP_Q_mac(nullptr, "CMAC", nullptr, "AES-128-CBC", nullptr,
                                  key, 16, data, size, result, sizeof result, &written));
    memcpy(dest, result, 4);
}

static void joinAccept(u1_t rx2Rate) {
    u1_t key[16];
    os_getDevKey(key);
    u1_t plain[17] = {0x20,1,2,3, 0x13,0,0, 4,3,2,0x26, rx2Rate,1};
    mic(key, plain, 13, plain+13);
    // JoinAccept uses the AES decrypt direction on the network side.
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    TEST_ASSERT_NOT_NULL(ctx);
    TEST_ASSERT_EQUAL(1, EVP_DecryptInit_ex(ctx, EVP_aes_128_ecb(), nullptr, key, nullptr));
    EVP_CIPHER_CTX_set_padding(ctx, 0);
    LMIC.frame[0] = plain[0];
    int length;
    TEST_ASSERT_EQUAL(1, EVP_DecryptUpdate(ctx, LMIC.frame+1, &length, plain+1, 16));
    EVP_CIPHER_CTX_free(ctx);
    TEST_ASSERT_EQUAL(16, length);
    LMIC.dataLen = 17;
}

static void downlink(bool ack, int txParam) {
    // B0 and unconfirmed downlink with optional TxParamSetupReq in FOpts.
    u1_t packet[26] = {0x49,0,0,0,0,1,4,3,2,0x26,0,0,0,0,0,8,
                       0x60,4,3,2,0x26,0,0,0};
    for (unsigned i=0; i<4; ++i) packet[10+i] = LMIC.seqnoDn >> (8*i);
    memcpy(packet+22, packet+10, 2);
    if (ack) packet[21] = 0x20;
    if (txParam >= 0) {
        packet[21] |= 2;
        packet[24] = 0x09;
        packet[25] = txParam;
        packet[15] += 2;
    }
    const auto length = packet[15];
    memcpy(LMIC.frame, packet+16, length);
    mic(LMIC.nwkKey, packet, 16+length, LMIC.frame+length);
    LMIC.dataLen = length+4;
}
