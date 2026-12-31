#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mcpg_winusb_swap mcpg_winusb_swap;

mcpg_winusb_swap* mcpg_winusb_acquire(uint16_t vid, uint16_t pid, uint32_t usb_address,
                                      char* err_buf, size_t err_len);

mcpg_winusb_swap* mcpg_winusb_prepare_accessory(char* err_buf, size_t err_len);

void mcpg_winusb_release(mcpg_winusb_swap* handle);

#ifdef __cplusplus
}
#endif
