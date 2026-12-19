// main/net_blufi_security.h —— BLUFI 安全协商（DH 交换 + AES-CFB + CRC），取自 FoloToy/ai-passport
// demo/blufi-provisioning（commit 9c039cc）的 demo_blufi_security，仅改名。
#pragma once

#include <stdbool.h>
#include <stdint.h>

void net_blufi_negotiate(uint8_t *data, int len, uint8_t **output_data,
                          int *output_len, bool *need_free);
int net_blufi_encrypt(uint8_t iv8, uint8_t *data, int len);
int net_blufi_decrypt(uint8_t iv8, uint8_t *data, int len);
uint16_t net_blufi_checksum(uint8_t iv8, uint8_t *data, int len);
int net_blufi_security_init(void);
void net_blufi_security_deinit(void);
