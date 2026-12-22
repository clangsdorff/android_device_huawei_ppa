//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#pragma once

#include <cstddef>
#include <cstdint>

// Values mirror drivers/connectivity/hi11xx/hi1102a/wifi/wal/wal_linux_cfgvendor.{c,h}.
namespace hisi {

constexpr uint32_t kVendorOui = 0x001A11;

constexpr uint32_t kSubcmdGetChannelList = 0x1009;
constexpr uint32_t kSubcmdGetFeatureSet = 0x100A;
constexpr uint32_t kSubcmdRandomMacOui = 0x100C;
constexpr uint32_t kSubcmdSetCountry = 0x100E;
constexpr uint32_t kSubcmdLstatsGetInfo = 0x1200;
constexpr uint32_t kSubcmdDebugGetVer = 0x1403;
constexpr uint32_t kSubcmdStartMkeepAlive = 0x1600;
constexpr uint32_t kSubcmdStopMkeepAlive = 0x1601;
constexpr uint32_t kSubcmdApfGetCapabilities = 0x1800;
constexpr uint32_t kSubcmdApfSetFilter = 0x1801;

constexpr uint16_t kAttrGscanBand = 12;
constexpr uint16_t kAttrGscanNumChannels = 36;
constexpr uint16_t kAttrGscanChannelList = 37;

constexpr uint16_t kAttrAndrRandomMacOui = 2;
constexpr uint16_t kAttrAndrCountry = 4;

constexpr uint16_t kAttrMkeepId = 0;
constexpr uint16_t kAttrMkeepIpPkt = 1;
constexpr uint16_t kAttrMkeepIpPktLen = 2;
constexpr uint16_t kAttrMkeepSrcMac = 3;
constexpr uint16_t kAttrMkeepDstMac = 4;
constexpr uint16_t kAttrMkeepPeriodMsec = 5;

constexpr uint16_t kAttrApfVersion = 0;
constexpr uint16_t kAttrApfMaxLen = 1;
constexpr uint16_t kAttrApfProgram = 2;
constexpr uint16_t kAttrApfProgramLen = 3;

constexpr uint32_t kBandMask24 = 1u << 0;
constexpr uint32_t kBandMask5 = 1u << 1;

constexpr uint32_t kFeatureLinkLayerStats = 0x10000;
constexpr size_t kMkeepMaxPktLen = 128;
constexpr size_t kApfMaxProgramLen = 512;

}  // namespace hisi
