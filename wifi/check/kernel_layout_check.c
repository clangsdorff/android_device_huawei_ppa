//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#include "shim_oal_ext_if.h"
#include "cfgvendor.h"
#include "mkeep.h"
#define SZ(t,n) _Static_assert(sizeof(t)==(n),#t)
#define OFF(t,m,n) _Static_assert(__builtin_offsetof(t,m)==(n),#t "." #m)
SZ(wal_wifi_channel_info_stru,16);
SZ(wal_wifi_channel_stat_stru,24);
SZ(wal_wifi_radio_stat_stru,308);
SZ(wal_wifi_interface_info_stru,72);
SZ(wal_wifi_rate_stru,8);
SZ(wal_wifi_rate_stat_stru,32);
SZ(wal_wifi_peer_info_stru,1044);
SZ(wal_wifi_wmm_ac_stat_stru,60);
SZ(wal_wifi_iface_stat_stru,1424);
SZ(mac_vowifi_nat_keep_alive_start_info_stru,28);
SZ(mac_vowifi_nat_keep_alive_basic_info_stru,4);
OFF(wal_wifi_iface_stat_stru,info,8);
OFF(wal_wifi_interface_info_stru,uc_mac_addr,4);
OFF(wal_wifi_interface_info_stru,state,12);
OFF(wal_wifi_interface_info_stru,roaming,16);
OFF(wal_wifi_interface_info_stru,ul_capabilities,20);
OFF(wal_wifi_interface_info_stru,uc_ssid,24);
OFF(wal_wifi_interface_info_stru,uc_bssid,57);
OFF(wal_wifi_interface_info_stru,uc_ap_country_str,63);
OFF(wal_wifi_interface_info_stru,uc_country_str,66);
OFF(wal_wifi_iface_stat_stru,ul_beacon_rx,80);
OFF(wal_wifi_iface_stat_stru,ull_average_tsf_offset,88);
OFF(wal_wifi_iface_stat_stru,ul_leaky_ap_detected,96);
OFF(wal_wifi_iface_stat_stru,ul_mgmt_rx,108);
OFF(wal_wifi_iface_stat_stru,l_rssi_mgmt,120);
OFF(wal_wifi_iface_stat_stru,ac,132);
OFF(wal_wifi_iface_stat_stru,ul_num_peers,372);
OFF(wal_wifi_iface_stat_stru,peer_info,376);
OFF(wal_wifi_peer_info_stru,uc_peer_mac_address,4);
OFF(wal_wifi_peer_info_stru,ul_capabilities,12);
OFF(wal_wifi_peer_info_stru,ul_num_rate,16);
OFF(wal_wifi_peer_info_stru,rate_stats,20);
OFF(wal_wifi_wmm_ac_stat_stru,ul_mpdu_lost,28);
OFF(wal_wifi_wmm_ac_stat_stru,ul_retries,32);
_Static_assert(sizeof(wal_wifi_radio_stat_stru)+sizeof(wal_wifi_iface_stat_stru)==1732,"blob");
_Static_assert(GSCAN_SUBCMD_GET_CHANNEL_LIST==0x1009,"a");
_Static_assert(ANDR_WIFI_SUBCMD_GET_FEATURE_SET==0x100a,"b");
_Static_assert(ANDR_WIFI_RANDOM_MAC_OUI==0x100c,"c");
_Static_assert(ANDR_WIFI_SET_COUNTRY==0x100e,"d");
_Static_assert(LSTATS_SUBCMD_GET_INFO==0x1200,"e");
_Static_assert(DEBUG_GET_VER==0x1403,"f");
_Static_assert(DEBUG_GET_FEATURE==0x1406,"g");
_Static_assert(WIFI_OFFLOAD_SUBCMD_START_MKEEP_ALIVE==0x1600 && WIFI_OFFLOAD_SUBCMD_STOP_MKEEP_ALIVE==0x1601,"h");
_Static_assert(APF_SUBCMD_GET_CAPABILITIES==0x1800 && APF_SUBCMD_SET_FILTER==0x1801,"i");
_Static_assert(GSCAN_ATTRIBUTE_BAND==12 && GSCAN_ATTRIBUTE_NUM_CHANNELS==36 && GSCAN_ATTRIBUTE_CHANNEL_LIST==37,"j");
_Static_assert(ANDR_WIFI_ATTRIBUTE_RANDOM_MAC_OUI==2 && ANDR_WIFI_ATTRIBUTE_COUNTRY==4,"k");
_Static_assert(MKEEP_ALIVE_ATTRIBUTE_IP_PKT==1 && MKEEP_ALIVE_ATTRIBUTE_IP_PKT_LEN==2 && MKEEP_ALIVE_ATTRIBUTE_PERIOD_MSEC==5,"l");
_Static_assert(WIFI_FEATURE_MKEEP_ALIVE==0x100000 && WIFI_FEATURE_LINK_LAYER_STATS==0x10000,"m");
_Static_assert(sizeof(wal_wifi_channel_width)==4 && sizeof(wal_wifi_interface_mode)==4,"enum");
