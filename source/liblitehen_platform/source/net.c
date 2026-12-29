/* Copyright (C) 2025 OnionHEN / LightningMods */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */

#include <litehen/net.h>

#include <ps5/net_ctl.h>

#include <string.h>

static void write_placeholder(char *out, size_t out_size) {
  /*
   * The previous shellui/util copies did
   *   memcpy(out, "IP NOT FOUND", sizeof(info.ip_address))
   * which reads 16 bytes out of a 13-byte string literal. Copy the literal's
   * real length instead.
   */
  const size_t len = sizeof(LITEHEN_NET_IP_UNKNOWN); /* includes the NUL */
  if (out_size < len) {
    out[0] = '\0';
    return;
  }
  memcpy(out, LITEHEN_NET_IP_UNKNOWN, len);
}

litehen_net_ip_status litehen_net_get_ip_address(char *out, size_t out_size) {
  SceNetCtlInfo info;

  if (out == NULL || out_size < LITEHEN_NET_IP_ADDRESS_SIZE) {
    return LITEHEN_NET_IP_BAD_BUFFER;
  }

  memset(&info, 0, sizeof(info));

  const int32_t ret = sceNetCtlGetInfo(SCE_NET_CTL_INFO_IP_ADDRESS, &info);
  if (ret < 0) {
    write_placeholder(out, out_size);
    switch ((uint32_t)ret) {
    case SCE_NET_CTL_ERROR_NOT_CONNECTED:
      return LITEHEN_NET_IP_DISCONNECTED;
    case SCE_NET_CTL_ERROR_NOT_AVAIL:
      return LITEHEN_NET_IP_UNAVAILABLE;
    default:
      return LITEHEN_NET_IP_ERROR;
    }
  }

  /* sceNetCtlGetInfo does not guarantee termination on a truncated field. */
  memcpy(out, info.ip_address, sizeof(info.ip_address));
  out[sizeof(info.ip_address) - 1] = '\0';
  return LITEHEN_NET_IP_OK;
}

bool litehen_net_has_ipv4(void) {
  char ip[LITEHEN_NET_IP_ADDRESS_SIZE];
  return litehen_net_get_ip_address(ip, sizeof(ip)) == LITEHEN_NET_IP_OK;
}
