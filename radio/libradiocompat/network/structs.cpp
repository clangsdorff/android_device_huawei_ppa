/*
 * Copyright (C) 2021 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "structs.h"

#include "commonStructs.h"

#include "collections.h"

#include <algorithm>
#include <android-base/logging.h>

namespace android::hardware::radio::compat {

namespace aidl = ::aidl::android::hardware::radio::network;
using ::aidl::android::hardware::radio::AccessNetwork;
using ::aidl::android::hardware::radio::RadioTechnology;

aidl::RadioBandMode toAidl(V1_0::RadioBandMode mode) {
    return aidl::RadioBandMode(mode);
}

aidl::GeranBands toAidl(V1_1::GeranBands band) {
    return aidl::GeranBands(band);
}

V1_1::GeranBands toHidl(aidl::GeranBands band) {
    return V1_1::GeranBands(band);
}

aidl::UtranBands toAidl(V1_5::UtranBands band) {
    return aidl::UtranBands(band);
}

V1_5::UtranBands toHidl(aidl::UtranBands band) {
    return V1_5::UtranBands(band);
}

aidl::EutranBands toAidl(V1_5::EutranBands band) {
    return aidl::EutranBands(band);
}

V1_5::EutranBands toHidl(aidl::EutranBands band) {
    return V1_5::EutranBands(band);
}

aidl::NgranBands toAidl(V1_5::NgranBands band) {
    return aidl::NgranBands(band);
}

V1_5::NgranBands toHidl(aidl::NgranBands band) {
    return V1_5::NgranBands(band);
}

V1_5::SignalThresholdInfo toHidl(const aidl::SignalThresholdInfo& info) {
    return {
            .signalMeasurement = static_cast<V1_5::SignalMeasurementType>(info.signalMeasurement),
            .hysteresisMs = info.hysteresisMs,
            .hysteresisDb = info.hysteresisDb,
            .thresholds = info.thresholds,
            .isEnabled = info.isEnabled,
    };
}

static aidl::RadioAccessSpecifierBands toAidl(const V1_5::RadioAccessSpecifier::Bands& bands) {
    using Discr = V1_5::RadioAccessSpecifier::Bands::hidl_discriminator;
    const auto discr = bands.getDiscriminator();

    if (discr == Discr::geranBands) return toAidl(bands.geranBands());
    if (discr == Discr::utranBands) return toAidl(bands.utranBands());
    if (discr == Discr::eutranBands) return toAidl(bands.eutranBands());
    if (discr == Discr::ngranBands) return toAidl(bands.ngranBands());

    return {};
}

static V1_5::RadioAccessSpecifier::Bands toHidl(const aidl::RadioAccessSpecifierBands& bands) {
    V1_5::RadioAccessSpecifier::Bands hidl;
    using Tag = aidl::RadioAccessSpecifierBands::Tag;

    if (bands.getTag() == Tag::geranBands) hidl.geranBands(toHidl(bands.get<Tag::geranBands>()));
    if (bands.getTag() == Tag::utranBands) hidl.utranBands(toHidl(bands.get<Tag::utranBands>()));
    if (bands.getTag() == Tag::eutranBands) hidl.eutranBands(toHidl(bands.get<Tag::eutranBands>()));
    if (bands.getTag() == Tag::ngranBands) hidl.ngranBands(toHidl(bands.get<Tag::ngranBands>()));

    return hidl;
}

AccessNetwork fromRadioAccessNetwork(V1_5::RadioAccessNetworks ran) {
    switch (ran) {
        case V1_5::RadioAccessNetworks::UNKNOWN:
            return AccessNetwork::UNKNOWN;
        case V1_5::RadioAccessNetworks::GERAN:
            return AccessNetwork::GERAN;
        case V1_5::RadioAccessNetworks::UTRAN:
            return AccessNetwork::UTRAN;
        case V1_5::RadioAccessNetworks::EUTRAN:
            return AccessNetwork::EUTRAN;
        case V1_5::RadioAccessNetworks::CDMA2000:
            return AccessNetwork::CDMA2000;
        case V1_5::RadioAccessNetworks::NGRAN:
            return AccessNetwork::NGRAN;
        default:
            return AccessNetwork::UNKNOWN;
    }
}

aidl::RadioAccessSpecifier toAidl(const V1_5::RadioAccessSpecifier& spec) {
    return {
            .accessNetwork = fromRadioAccessNetwork(spec.radioAccessNetwork),
            .bands = toAidl(spec.bands),
            .channels = spec.channels,
    };
}

V1_5::RadioAccessNetworks toRadioAccessNetworks(AccessNetwork val) {
    switch (val) {
        case AccessNetwork::UNKNOWN:
            return V1_5::RadioAccessNetworks::UNKNOWN;
        case AccessNetwork::GERAN:
            return V1_5::RadioAccessNetworks::GERAN;
        case AccessNetwork::UTRAN:
            return V1_5::RadioAccessNetworks::UTRAN;
        case AccessNetwork::EUTRAN:
            return V1_5::RadioAccessNetworks::EUTRAN;
        case AccessNetwork::CDMA2000:
            return V1_5::RadioAccessNetworks::CDMA2000;
        case AccessNetwork::NGRAN:
            return V1_5::RadioAccessNetworks::NGRAN;
        case AccessNetwork::IWLAN:
        default:
            return V1_5::RadioAccessNetworks::UNKNOWN;
    }
}

V1_5::RadioAccessSpecifier toHidl(const aidl::RadioAccessSpecifier& spec) {
    return {
            .radioAccessNetwork = toRadioAccessNetworks(spec.accessNetwork),
            .bands = toHidl(spec.bands),
            .channels = spec.channels,
    };
}

V1_5::NetworkScanRequest toHidl(const aidl::NetworkScanRequest& req) {
    return {
            .type = static_cast<V1_1::ScanType>(req.type),
            .interval = req.interval,
            .specifiers = toHidl(req.specifiers),
            .maxSearchTime = req.maxSearchTime,
            .incrementalResults = req.incrementalResults,
            .incrementalResultsPeriodicity = req.incrementalResultsPeriodicity,
            .mccMncs = toHidl(req.mccMncs),
    };
}

static aidl::OperatorInfo toAidl(const V1_2::CellIdentityOperatorNames& names) {
    return {
            .alphaLong = names.alphaLong,
            .alphaShort = names.alphaShort,
            .operatorNumeric = "",
            .status = aidl::OperatorInfo::STATUS_UNKNOWN,
    };
}

static aidl::CellIdentityGsm toAidl(const V1_5::CellIdentityGsm& ci) {
    return {
            .mcc = ci.base.base.mcc,
            .mnc = ci.base.base.mnc,
            .lac = ci.base.base.lac,
            .cid = ci.base.base.cid,
            .arfcn = ci.base.base.arfcn,
            .bsic = static_cast<int8_t>(ci.base.base.bsic),
            .operatorNames = toAidl(ci.base.operatorNames),
            .additionalPlmns = toAidl(ci.additionalPlmns),
    };
}

aidl::ClosedSubscriberGroupInfo toAidl(const V1_5::ClosedSubscriberGroupInfo& info) {
    return {
            .csgIndication = info.csgIndication,
            .homeNodebName = info.homeNodebName,
            .csgIdentity = info.csgIdentity,
    };
}

static std::optional<aidl::ClosedSubscriberGroupInfo> toAidl(const V1_5::OptionalCsgInfo& opt) {
    using descr = V1_5::OptionalCsgInfo::hidl_discriminator;
    if (opt.getDiscriminator() == descr::noinit) return std::nullopt;
    return toAidl(opt.csgInfo());
}

static aidl::CellIdentityWcdma toAidl(const V1_5::CellIdentityWcdma& ci) {
    return {
            .mcc = ci.base.base.mcc,
            .mnc = ci.base.base.mnc,
            .lac = ci.base.base.lac,
            .cid = ci.base.base.cid,
            .psc = ci.base.base.psc,
            .uarfcn = ci.base.base.uarfcn,
            .operatorNames = toAidl(ci.base.operatorNames),
            .additionalPlmns = toAidl(ci.additionalPlmns),
            .csgInfo = toAidl(ci.optionalCsgInfo),
    };
}

static aidl::CellIdentityTdscdma toAidl(const V1_5::CellIdentityTdscdma& ci) {
    return {
            .mcc = ci.base.base.mcc,
            .mnc = ci.base.base.mnc,
            .lac = ci.base.base.lac,
            .cid = ci.base.base.cid,
            .cpid = ci.base.base.cpid,
            .uarfcn = ci.base.uarfcn,
            .operatorNames = toAidl(ci.base.operatorNames),
            .additionalPlmns = toAidl(ci.additionalPlmns),
            .csgInfo = toAidl(ci.optionalCsgInfo),
    };
}

static aidl::CellIdentityCdma toAidl(const V1_2::CellIdentityCdma& ci) {
    return {
            .networkId = ci.base.networkId,
            .systemId = ci.base.systemId,
            .baseStationId = ci.base.baseStationId,
            .longitude = ci.base.longitude,
            .latitude = ci.base.latitude,
            .operatorNames = toAidl(ci.operatorNames),
    };
}

static aidl::CellIdentityLte toAidl(const V1_5::CellIdentityLte& ci) {
    return {
            .mcc = ci.base.base.mcc,
            .mnc = ci.base.base.mnc,
            .ci = ci.base.base.ci,
            .pci = ci.base.base.pci,
            .tac = ci.base.base.tac,
            .earfcn = ci.base.base.earfcn,
            .operatorNames = toAidl(ci.base.operatorNames),
            .bandwidth = ci.base.bandwidth > 0 ? ci.base.bandwidth : INT32_MAX,
            .additionalPlmns = toAidl(ci.additionalPlmns),
            .csgInfo = toAidl(ci.optionalCsgInfo),
            .bands = toAidl(ci.bands),
    };
}

static aidl::CellIdentityNr toAidl(const V1_5::CellIdentityNr& ci) {
    return {
            .mcc = ci.base.mcc,
            .mnc = ci.base.mnc,
            .nci = static_cast<int64_t>(ci.base.nci),
            .pci = static_cast<int32_t>(ci.base.pci),
            .tac = ci.base.tac,
            .nrarfcn = ci.base.nrarfcn,
            .operatorNames = toAidl(ci.base.operatorNames),
            .additionalPlmns = toAidl(ci.additionalPlmns),
            .bands = toAidl(ci.bands),
    };
}

aidl::CellIdentity toAidl(const V1_5::CellIdentity& ci) {
    using Discr = V1_5::CellIdentity::hidl_discriminator;
    const auto discr = ci.getDiscriminator();

    if (discr == Discr::gsm) return toAidl(ci.gsm());
    if (discr == Discr::wcdma) return toAidl(ci.wcdma());
    if (discr == Discr::tdscdma) return toAidl(ci.tdscdma());
    if (discr == Discr::cdma) return toAidl(ci.cdma());
    if (discr == Discr::lte) return toAidl(ci.lte());
    if (discr == Discr::nr) return toAidl(ci.nr());

    return {};
}

static std::optional<aidl::BarringTypeSpecificInfo>  //
toAidl(const V1_5::BarringInfo::BarringTypeSpecificInfo& opt) {
    using discr = V1_5::BarringInfo::BarringTypeSpecificInfo::hidl_discriminator;
    if (opt.getDiscriminator() == discr::noinit) return std::nullopt;

    const auto& info = opt.conditional();
    return aidl::BarringTypeSpecificInfo{
            .factor = info.factor,
            .timeSeconds = info.timeSeconds,
            .isBarred = info.isBarred,
    };
}

aidl::BarringInfo toAidl(const V1_5::BarringInfo& info) {
    return {
            .serviceType = static_cast<int32_t>(info.serviceType),
            .barringType = static_cast<int32_t>(info.barringType),
            .barringTypeSpecificInfo = toAidl(info.barringTypeSpecificInfo),
    };
}

// balong-ril fills SignalStrength with raw negative dBm/dB from ^CERSSI and
// stock libril only negates LTE RSRP, leaving GSM/WCDMA/LTE RSRQ negative.
static int32_t normalizeRssiAsu(int32_t val) {
    if (val >= 0) return val <= 31 || val == 99 ? val : INT32_MAX;
    if (val < -120) return INT32_MAX;
    return std::clamp((val + 113) / 2, 0, 31);
}

static int32_t normalizeWcdmaRscpAsu(int32_t val) {
    if (val >= 0) return val;
    if (val < -120) return INT32_MAX;
    return std::clamp(val + 120, 0, 96);
}

static int32_t normalizeWcdmaEcnoAsu(int32_t val) {
    if (val >= 0) return val;
    if (val < -32) return INT32_MAX;
    return std::clamp((val + 24) * 2, 0, 49);
}

static int32_t normalizeNegated(int32_t val) {
    if (val < 0 && val > INT32_MIN) return -val;
    return val;
}

static aidl::GsmSignalStrength toAidl(const V1_0::GsmSignalStrength& sig) {
    return {
            .signalStrength = normalizeRssiAsu(static_cast<int32_t>(sig.signalStrength)),
            .bitErrorRate = static_cast<int32_t>(sig.bitErrorRate),
            .timingAdvance = sig.timingAdvance,
    };
}

static aidl::CellInfoGsm toAidl(const V1_5::CellInfoGsm& info) {
    return {
            .cellIdentityGsm = toAidl(info.cellIdentityGsm),
            .signalStrengthGsm = toAidl(info.signalStrengthGsm),
    };
}

static aidl::WcdmaSignalStrength toAidl(const V1_2::WcdmaSignalStrength& sig) {
    int32_t rssi = normalizeRssiAsu(sig.base.signalStrength);
    int32_t rscp = normalizeWcdmaRscpAsu(static_cast<int32_t>(sig.rscp));
    // 255 is the HIDL "unknown" rscp, it must not turn into a full-scale rssi
    if (rssi == INT32_MAX && rscp >= 0 && rscp <= 96) {
        rssi = std::clamp((rscp - 7) / 2, 0, 31);
    }
    return {
            .signalStrength = rssi,
            .bitErrorRate = sig.base.bitErrorRate,
            .rscp = rscp,
            .ecno = normalizeWcdmaEcnoAsu(static_cast<int32_t>(sig.ecno)),
    };
}

static aidl::CellInfoWcdma toAidl(const V1_5::CellInfoWcdma& info) {
    return {
            .cellIdentityWcdma = toAidl(info.cellIdentityWcdma),
            .signalStrengthWcdma = toAidl(info.signalStrengthWcdma),
    };
}

static aidl::TdscdmaSignalStrength toAidl(const V1_2::TdscdmaSignalStrength& sig) {
    return {
            .signalStrength = static_cast<int32_t>(sig.signalStrength),
            .bitErrorRate = static_cast<int32_t>(sig.bitErrorRate),
            .rscp = static_cast<int32_t>(sig.rscp),
    };
}

static aidl::CellInfoTdscdma toAidl(const V1_5::CellInfoTdscdma& info) {
    return {
            .cellIdentityTdscdma = toAidl(info.cellIdentityTdscdma),
            .signalStrengthTdscdma = toAidl(info.signalStrengthTdscdma),
    };
}

static aidl::LteSignalStrength toAidl(const V1_6::LteSignalStrength& sig) {
    return {
            .signalStrength = normalizeRssiAsu(static_cast<int32_t>(sig.base.signalStrength)),
            .rsrp = normalizeNegated(static_cast<int32_t>(sig.base.rsrp)),
            .rsrq = normalizeNegated(static_cast<int32_t>(sig.base.rsrq)),
            .rssnr = sig.base.rssnr,
            .cqi = static_cast<int32_t>(sig.base.cqi),
            .timingAdvance = static_cast<int32_t>(sig.base.timingAdvance),
            .cqiTableIndex = static_cast<int32_t>(sig.cqiTableIndex),
    };
}

static aidl::LteSignalStrength toAidl(const V1_0::LteSignalStrength& sig) {
    return toAidl({sig, 0});
}

static aidl::CellInfoLte toAidl(const V1_5::CellInfoLte& info) {
    return {
            .cellIdentityLte = toAidl(info.cellIdentityLte),
            .signalStrengthLte = toAidl(info.signalStrengthLte),
    };
}

static aidl::CellInfoLte toAidl(const V1_6::CellInfoLte& info) {
    return {
            .cellIdentityLte = toAidl(info.cellIdentityLte),
            .signalStrengthLte = toAidl(info.signalStrengthLte),
    };
}

static aidl::NrSignalStrength toAidl(const V1_6::NrSignalStrength& sig) {
    return {
            .ssRsrp = sig.base.ssRsrp,
            .ssRsrq = sig.base.ssRsrq,
            .ssSinr = sig.base.ssSinr,
            .csiRsrp = sig.base.csiRsrp,
            .csiRsrq = sig.base.csiRsrq,
            .csiSinr = sig.base.csiSinr,
            .csiCqiTableIndex = static_cast<int32_t>(sig.csiCqiTableIndex),
            .csiCqiReport = sig.csiCqiReport,
    };
}

static aidl::NrSignalStrength toAidl(const V1_4::NrSignalStrength& sig) {
    return toAidl({sig, 0, 0});
}

static aidl::CellInfoNr toAidl(const V1_5::CellInfoNr& info) {
    return {
            .cellIdentityNr = toAidl(info.cellIdentityNr),
            .signalStrengthNr = toAidl(info.signalStrengthNr),
    };
}

static aidl::CellInfoNr toAidl(const V1_6::CellInfoNr& info) {
    return {
            .cellIdentityNr = toAidl(info.cellIdentityNr),
            .signalStrengthNr = toAidl(info.signalStrengthNr),
    };
}

static aidl::CdmaSignalStrength toAidl(const V1_0::CdmaSignalStrength& sig) {
    return {
            .dbm = static_cast<int32_t>(sig.dbm),
            .ecio = static_cast<int32_t>(sig.ecio),
    };
}

static aidl::EvdoSignalStrength toAidl(const V1_0::EvdoSignalStrength& sig) {
    return {
            .dbm = static_cast<int32_t>(sig.dbm),
            .ecio = static_cast<int32_t>(sig.ecio),
            .signalNoiseRatio = static_cast<int32_t>(sig.signalNoiseRatio),
    };
}

static aidl::CellInfoCdma toAidl(const V1_2::CellInfoCdma& info) {
    return {
            .cellIdentityCdma = toAidl(info.cellIdentityCdma),
            .signalStrengthCdma = toAidl(info.signalStrengthCdma),
            .signalStrengthEvdo = toAidl(info.signalStrengthEvdo),
    };
}

static aidl::CellInfoRatSpecificInfo toAidl(const V1_5::CellInfo::CellInfoRatSpecificInfo& ci) {
    using Discr = V1_5::CellInfo::CellInfoRatSpecificInfo::hidl_discriminator;
    const auto discr = ci.getDiscriminator();

    if (discr == Discr::gsm) return toAidl(ci.gsm());
    if (discr == Discr::wcdma) return toAidl(ci.wcdma());
    if (discr == Discr::tdscdma) return toAidl(ci.tdscdma());
    if (discr == Discr::lte) return toAidl(ci.lte());
    if (discr == Discr::nr) return toAidl(ci.nr());
    if (discr == Discr::cdma) return toAidl(ci.cdma());

    return {};
}

static aidl::CellInfoRatSpecificInfo toAidl(const V1_6::CellInfo::CellInfoRatSpecificInfo& ci) {
    using Discr = V1_6::CellInfo::CellInfoRatSpecificInfo::hidl_discriminator;
    const auto discr = ci.getDiscriminator();

    if (discr == Discr::gsm) return toAidl(ci.gsm());
    if (discr == Discr::wcdma) return toAidl(ci.wcdma());
    if (discr == Discr::tdscdma) return toAidl(ci.tdscdma());
    if (discr == Discr::lte) return toAidl(ci.lte());
    if (discr == Discr::nr) return toAidl(ci.nr());
    if (discr == Discr::cdma) return toAidl(ci.cdma());

    return {};
}

aidl::CellInfo toAidl(const V1_5::CellInfo& info) {
    return {
            .registered = info.registered,
            // ignored: timeStampType and timeStamp
            .connectionStatus = aidl::CellConnectionStatus(info.connectionStatus),
            .ratSpecificInfo = toAidl(info.ratSpecificInfo),
    };
}

aidl::CellInfo toAidl(const V1_6::CellInfo& info) {
    return {
            .registered = info.registered,
            .connectionStatus = aidl::CellConnectionStatus(info.connectionStatus),
            .ratSpecificInfo = toAidl(info.ratSpecificInfo),
    };
}

aidl::LinkCapacityEstimate toAidl(const V1_2::LinkCapacityEstimate& e) {
    return {
            .downlinkCapacityKbps = static_cast<int32_t>(e.downlinkCapacityKbps),
            .uplinkCapacityKbps = static_cast<int32_t>(e.uplinkCapacityKbps),
    };
}

aidl::LinkCapacityEstimate toAidl(const V1_6::LinkCapacityEstimate& e) {
    return {
            .downlinkCapacityKbps = static_cast<int32_t>(e.downlinkCapacityKbps),
            .uplinkCapacityKbps = static_cast<int32_t>(e.uplinkCapacityKbps),
            .secondaryDownlinkCapacityKbps = static_cast<int32_t>(e.secondaryDownlinkCapacityKbps),
            .secondaryUplinkCapacityKbps = static_cast<int32_t>(e.secondaryUplinkCapacityKbps),
    };
}

static aidl::PhysicalChannelConfigBand toAidl(const V1_6::PhysicalChannelConfig::Band& band) {
    using Discr = V1_6::PhysicalChannelConfig::Band::hidl_discriminator;
    const auto discr = band.getDiscriminator();

    if (discr == Discr::geranBand) return aidl::GeranBands(band.geranBand());
    if (discr == Discr::utranBand) return aidl::UtranBands(band.utranBand());
    if (discr == Discr::eutranBand) return aidl::EutranBands(band.eutranBand());
    if (discr == Discr::ngranBand) return aidl::NgranBands(band.ngranBand());

    return {};
}

aidl::PhysicalChannelConfig toAidl(const V1_4::PhysicalChannelConfig& cfg) {
    int32_t downlinkChannelNumber = 0;
    // ignored rfInfo.range
    using Discr = V1_4::RadioFrequencyInfo::hidl_discriminator;
    if (cfg.rfInfo.getDiscriminator() == Discr::channelNumber) {
        downlinkChannelNumber = cfg.rfInfo.channelNumber();
    }

    return {
            .status = aidl::CellConnectionStatus(cfg.base.status),
            .rat = RadioTechnology(cfg.rat),
            .downlinkChannelNumber = downlinkChannelNumber,
            .cellBandwidthDownlinkKhz = cfg.base.cellBandwidthDownlink,
            .contextIds = cfg.contextIds,
            .physicalCellId = static_cast<int32_t>(cfg.physicalCellId),
    };
}

aidl::PhysicalChannelConfig toAidl(const V1_6::PhysicalChannelConfig& cfg) {
    return {
            .status = aidl::CellConnectionStatus(cfg.status),
            .rat = RadioTechnology(cfg.rat),
            .downlinkChannelNumber = cfg.downlinkChannelNumber,
            .uplinkChannelNumber = cfg.uplinkChannelNumber,
            .cellBandwidthDownlinkKhz = cfg.cellBandwidthDownlinkKhz,
            .cellBandwidthUplinkKhz = cfg.cellBandwidthUplinkKhz,
            .contextIds = cfg.contextIds,
            .physicalCellId = static_cast<int32_t>(cfg.physicalCellId),
            .band = toAidl(cfg.band),
    };
}

aidl::SignalStrength toAidl(const V1_4::SignalStrength& sig) {
    return {
            .gsm = toAidl(sig.gsm),
            .cdma = toAidl(sig.cdma),
            .evdo = toAidl(sig.evdo),
            .lte = toAidl(sig.lte),
            .tdscdma = toAidl(sig.tdscdma),
            .wcdma = toAidl(sig.wcdma),
            .nr = toAidl(sig.nr),
    };
}

aidl::SignalStrength toAidl(const V1_6::SignalStrength& sig) {
    return {
            .gsm = toAidl(sig.gsm),
            .cdma = toAidl(sig.cdma),
            .evdo = toAidl(sig.evdo),
            .lte = toAidl(sig.lte),
            .tdscdma = toAidl(sig.tdscdma),
            .wcdma = toAidl(sig.wcdma),
            .nr = toAidl(sig.nr),
    };
}

aidl::NetworkScanResult toAidl(const V1_5::NetworkScanResult& res) {
    return {
            .status = static_cast<int32_t>(res.status),
            .error = toAidl(res.error),
            .networkInfos = toAidl(res.networkInfos),
    };
}

aidl::NetworkScanResult toAidl(const V1_6::NetworkScanResult& res) {
    return {
            .status = static_cast<int32_t>(res.status),
            .error = toAidl(res.error),
            .networkInfos = toAidl(res.networkInfos),
    };
}

aidl::SuppSvcNotification toAidl(const V1_0::SuppSvcNotification& svc) {
    return {
            .isMT = svc.isMT,
            .code = svc.code,
            .index = svc.index,
            .type = svc.type,
            .number = svc.number,
    };
}

aidl::OperatorInfo toAidl(const V1_0::OperatorInfo& info) {
    return {
            .alphaLong = info.alphaLong,
            .alphaShort = info.alphaShort,
            .operatorNumeric = info.operatorNumeric,
            .status = static_cast<int32_t>(info.status),
    };
}

static aidl::Cdma2000RegistrationInfo  //
toAidl(const V1_5::RegStateResult::AccessTechnologySpecificInfo::Cdma2000RegistrationInfo& info) {
    return {
            .cssSupported = info.cssSupported,
            .roamingIndicator = info.roamingIndicator,
            .systemIsInPrl = static_cast<int32_t>(info.systemIsInPrl),
            .defaultRoamingIndicator = info.defaultRoamingIndicator,
    };
}

static aidl::LteVopsInfo toAidl(const V1_4::LteVopsInfo& info) {
    return {
            .isVopsSupported = info.isVopsSupported,
            .isEmcBearerSupported = info.isEmcBearerSupported,
    };
}

static aidl::NrIndicators toAidl(const V1_4::NrIndicators& info) {
    return {
            .isEndcAvailable = info.isEndcAvailable,
            .isDcNrRestricted = info.isDcNrRestricted,
            .isNrAvailable = info.isNrAvailable,
    };
}

static aidl::EutranRegistrationInfo  //
toAidl(const V1_5::RegStateResult::AccessTechnologySpecificInfo::EutranRegistrationInfo& info) {
    return {
            .lteVopsInfo = toAidl(info.lteVopsInfo),
            .nrIndicators = toAidl(info.nrIndicators),
            .lteAttachResultType = aidl::EutranRegistrationInfo::AttachResultType::COMBINED,
    };
}

static aidl::NrVopsInfo toAidl(const V1_6::NrVopsInfo& info) {
    return {
            .vopsSupported = static_cast<int8_t>(info.vopsSupported),
            .emcSupported = static_cast<int8_t>(info.emcSupported),
            .emfSupported = static_cast<int8_t>(info.emfSupported),
    };
}

static aidl::AccessTechnologySpecificInfo  //
toAidl(const V1_5::RegStateResult::AccessTechnologySpecificInfo& info) {
    using Discr = V1_5::RegStateResult::AccessTechnologySpecificInfo::hidl_discriminator;
    const auto discr = info.getDiscriminator();

    if (discr == Discr::cdmaInfo) return toAidl(info.cdmaInfo());
    if (discr == Discr::eutranInfo) return toAidl(info.eutranInfo());

    return {};
}

static aidl::AccessTechnologySpecificInfo  //
toAidl(const V1_6::RegStateResult::AccessTechnologySpecificInfo& info) {
    using Discr = V1_6::RegStateResult::AccessTechnologySpecificInfo::hidl_discriminator;
    const auto discr = info.getDiscriminator();

    if (discr == Discr::cdmaInfo) return toAidl(info.cdmaInfo());
    if (discr == Discr::eutranInfo) return toAidl(info.eutranInfo());
    if (discr == Discr::ngranNrVopsInfo) return toAidl(info.ngranNrVopsInfo());
    if (discr == Discr::geranDtmSupported) {
        using T = aidl::AccessTechnologySpecificInfo;
        return T::make<T::Tag::geranDtmSupported>(info.geranDtmSupported());
    }

    return {};
}

aidl::RegStateResult toAidl(const V1_5::RegStateResult& res) {
    return {
            .regState = aidl::RegState(res.regState),
            .rat = RadioTechnology(res.rat),
            .reasonForDenial = aidl::RegistrationFailCause(res.reasonForDenial),
            .cellIdentity = toAidl(res.cellIdentity),
            .registeredPlmn = res.registeredPlmn,
            .accessTechnologySpecificInfo = toAidl(res.accessTechnologySpecificInfo),
    };
}

aidl::RegStateResult toAidl(const V1_6::RegStateResult& res) {
    return {
            .regState = aidl::RegState(res.regState),
            .rat = RadioTechnology(res.rat),
            .reasonForDenial = aidl::RegistrationFailCause(res.reasonForDenial),
            .cellIdentity = toAidl(res.cellIdentity),
            .registeredPlmn = res.registeredPlmn,
            .accessTechnologySpecificInfo = toAidl(res.accessTechnologySpecificInfo),
    };
}

aidl::LceDataInfo toAidl(const V1_0::LceDataInfo& info) {
    return {
            .lastHopCapacityKbps = static_cast<int32_t>(info.lastHopCapacityKbps),
            .confidenceLevel = static_cast<int8_t>(info.confidenceLevel),
            .lceSuspended = info.lceSuspended,
    };
}

static V1_1::RadioAccessSpecifier toHidl11(const aidl::RadioAccessSpecifier& spec) {
    V1_1::RadioAccessSpecifier out = {};
    using Tag = aidl::RadioAccessSpecifierBands::Tag;

    if (spec.accessNetwork == AccessNetwork::GERAN) {
        out.radioAccessNetwork = V1_1::RadioAccessNetworks::GERAN;
    } else if (spec.accessNetwork == AccessNetwork::UTRAN) {
        out.radioAccessNetwork = V1_1::RadioAccessNetworks::UTRAN;
    } else {
        out.radioAccessNetwork = V1_1::RadioAccessNetworks::EUTRAN;
    }

    if (spec.bands.getTag() == Tag::geranBands) {
        const auto& bands = spec.bands.get<Tag::geranBands>();
        out.geranBands.resize(bands.size());
        for (size_t i = 0; i < bands.size(); i++) {
            out.geranBands[i] = V1_1::GeranBands(bands[i]);
        }
    } else if (spec.bands.getTag() == Tag::utranBands) {
        const auto& bands = spec.bands.get<Tag::utranBands>();
        out.utranBands.resize(bands.size());
        for (size_t i = 0; i < bands.size(); i++) {
            out.utranBands[i] = V1_1::UtranBands(bands[i]);
        }
    } else if (spec.bands.getTag() == Tag::eutranBands) {
        const auto& bands = spec.bands.get<Tag::eutranBands>();
        out.eutranBands.resize(bands.size());
        for (size_t i = 0; i < bands.size(); i++) {
            out.eutranBands[i] = V1_1::EutranBands(bands[i]);
        }
    }
    out.channels = hidl_vec<int32_t>(spec.channels);
    return out;
}

hidl_vec<V1_1::RadioAccessSpecifier> toHidl11(const std::vector<aidl::RadioAccessSpecifier>& specs) {
    std::vector<V1_1::RadioAccessSpecifier> out;
    for (const auto& spec : specs) {
        if (spec.accessNetwork != AccessNetwork::GERAN &&
            spec.accessNetwork != AccessNetwork::UTRAN &&
            spec.accessNetwork != AccessNetwork::EUTRAN) {
            continue;
        }
        out.push_back(toHidl11(spec));
    }
    return hidl_vec<V1_1::RadioAccessSpecifier>(out);
}

V1_2::NetworkScanRequest toHidl12(const aidl::NetworkScanRequest& req) {
    V1_2::NetworkScanRequest out = {};
    out.type = static_cast<V1_1::ScanType>(req.type);
    out.interval = req.interval;
    out.specifiers = toHidl11(req.specifiers);
    out.maxSearchTime = req.maxSearchTime;
    out.incrementalResults = req.incrementalResults;
    out.incrementalResultsPeriodicity = req.incrementalResultsPeriodicity;
    out.mccMncs = toHidl(req.mccMncs);
    return out;
}

static V1_2::CellIdentityGsm upgradeCi(const V1_0::CellIdentityGsm& ci) {
    V1_2::CellIdentityGsm out = {};
    out.base = ci;
    return out;
}

static V1_2::CellIdentityWcdma upgradeCi(const V1_0::CellIdentityWcdma& ci) {
    V1_2::CellIdentityWcdma out = {};
    out.base = ci;
    return out;
}

static V1_2::CellIdentityCdma upgradeCi(const V1_0::CellIdentityCdma& ci) {
    V1_2::CellIdentityCdma out = {};
    out.base = ci;
    return out;
}

static V1_2::CellIdentityLte upgradeCi(const V1_0::CellIdentityLte& ci) {
    V1_2::CellIdentityLte out = {};
    out.base = ci;
    out.bandwidth = INT32_MAX;
    return out;
}

static V1_2::CellIdentityTdscdma upgradeCi(const V1_0::CellIdentityTdscdma& ci) {
    V1_2::CellIdentityTdscdma out = {};
    out.base = ci;
    out.uarfcn = INT32_MAX;
    return out;
}

static V1_5::CellIdentityGsm upgradeCi(const V1_2::CellIdentityGsm& ci) {
    V1_5::CellIdentityGsm out = {};
    out.base = ci;
    return out;
}

static V1_5::CellIdentityWcdma upgradeCi(const V1_2::CellIdentityWcdma& ci) {
    V1_5::CellIdentityWcdma out = {};
    out.base = ci;
    return out;
}

static V1_5::CellIdentityLte upgradeCi(const V1_2::CellIdentityLte& ci) {
    V1_5::CellIdentityLte out = {};
    out.base = ci;
    return out;
}

static V1_5::CellIdentityTdscdma upgradeCi(const V1_2::CellIdentityTdscdma& ci) {
    V1_5::CellIdentityTdscdma out = {};
    out.base = ci;
    return out;
}

static V1_5::CellIdentityNr upgradeCi(const V1_4::CellIdentityNr& ci) {
    V1_5::CellIdentityNr out = {};
    out.base = ci;
    return out;
}

static V1_2::CellIdentity upgradeCi(const V1_0::CellIdentity& ci) {
    V1_2::CellIdentity out = {};
    out.cellInfoType = ci.cellInfoType;
    out.cellIdentityGsm.resize(ci.cellIdentityGsm.size());
    for (size_t i = 0; i < ci.cellIdentityGsm.size(); i++) {
        out.cellIdentityGsm[i] = upgradeCi(ci.cellIdentityGsm[i]);
    }
    out.cellIdentityWcdma.resize(ci.cellIdentityWcdma.size());
    for (size_t i = 0; i < ci.cellIdentityWcdma.size(); i++) {
        out.cellIdentityWcdma[i] = upgradeCi(ci.cellIdentityWcdma[i]);
    }
    out.cellIdentityCdma.resize(ci.cellIdentityCdma.size());
    for (size_t i = 0; i < ci.cellIdentityCdma.size(); i++) {
        out.cellIdentityCdma[i] = upgradeCi(ci.cellIdentityCdma[i]);
    }
    out.cellIdentityLte.resize(ci.cellIdentityLte.size());
    for (size_t i = 0; i < ci.cellIdentityLte.size(); i++) {
        out.cellIdentityLte[i] = upgradeCi(ci.cellIdentityLte[i]);
    }
    out.cellIdentityTdscdma.resize(ci.cellIdentityTdscdma.size());
    for (size_t i = 0; i < ci.cellIdentityTdscdma.size(); i++) {
        out.cellIdentityTdscdma[i] = upgradeCi(ci.cellIdentityTdscdma[i]);
    }
    return out;
}

static V1_5::CellIdentity upgradeCi(const V1_2::CellIdentity& ci) {
    V1_5::CellIdentity out;
    switch (ci.cellInfoType) {
        case V1_0::CellInfoType::GSM:
            if (ci.cellIdentityGsm.size() > 0) out.gsm(upgradeCi(ci.cellIdentityGsm[0]));
            break;
        case V1_0::CellInfoType::WCDMA:
            if (ci.cellIdentityWcdma.size() > 0) out.wcdma(upgradeCi(ci.cellIdentityWcdma[0]));
            break;
        case V1_0::CellInfoType::TD_SCDMA:
            if (ci.cellIdentityTdscdma.size() > 0) {
                out.tdscdma(upgradeCi(ci.cellIdentityTdscdma[0]));
            }
            break;
        case V1_0::CellInfoType::LTE:
            if (ci.cellIdentityLte.size() > 0) out.lte(upgradeCi(ci.cellIdentityLte[0]));
            break;
        case V1_0::CellInfoType::CDMA:
            if (ci.cellIdentityCdma.size() > 0) out.cdma(ci.cellIdentityCdma[0]);
            break;
        default:
            break;
    }
    return out;
}

static uint32_t tdscdmaRscpToAsu(uint32_t rscp) {
    // 1.0 reports -dBm (25..120), 1.2 expects ASU (0..96)
    if (rscp < 25 || rscp > 120) return INT32_MAX;
    return 120 - rscp;
}

static V1_2::TdscdmaSignalStrength upgradeSs(const V1_0::TdScdmaSignalStrength& sig) {
    V1_2::TdscdmaSignalStrength out = {};
    out.signalStrength = INT32_MAX;
    out.bitErrorRate = INT32_MAX;
    out.rscp = tdscdmaRscpToAsu(sig.rscp);
    return out;
}

static V1_2::WcdmaSignalStrength upgradeSs(const V1_0::WcdmaSignalStrength& sig) {
    V1_2::WcdmaSignalStrength out = {};
    out.base = sig;
    out.rscp = INT32_MAX;
    out.ecno = INT32_MAX;
    return out;
}

static V1_2::WcdmaSignalStrength unknownWcdmaSignal() {
    V1_0::WcdmaSignalStrength base = {};
    base.signalStrength = INT32_MAX;
    base.bitErrorRate = INT32_MAX;
    return upgradeSs(base);
}

static V1_4::NrSignalStrength unknownNrSignal() {
    V1_4::NrSignalStrength out = {};
    out.ssRsrp = INT32_MAX;
    out.ssRsrq = INT32_MAX;
    out.ssSinr = INT32_MAX;
    out.csiRsrp = INT32_MAX;
    out.csiRsrq = INT32_MAX;
    out.csiSinr = INT32_MAX;
    return out;
}

aidl::SignalStrength toAidlLegacy(const V1_0::SignalStrength& sig) {
    V1_4::SignalStrength up = {};
    up.gsm = sig.gw;
    up.cdma = sig.cdma;
    up.evdo = sig.evdo;
    up.lte = sig.lte;
    up.tdscdma = upgradeSs(sig.tdScdma);
    up.wcdma = unknownWcdmaSignal();
    up.nr = unknownNrSignal();
    return toAidl(up);
}

aidl::SignalStrength toAidlLegacy(const V1_2::SignalStrength& sig) {
    V1_4::SignalStrength up = {};
    up.gsm = sig.gsm;
    up.cdma = sig.cdma;
    up.evdo = sig.evdo;
    up.lte = sig.lte;
    up.tdscdma = upgradeSs(sig.tdScdma);
    up.wcdma = sig.wcdma;
    up.nr = unknownNrSignal();
    return toAidl(up);
}

static V1_5::CellInfo makeCellInfo(bool registered, V1_0::TimeStampType timeStampType,
                                   uint64_t timeStamp, V1_2::CellConnectionStatus status) {
    V1_5::CellInfo out = {};
    out.registered = registered;
    out.timeStampType = timeStampType;
    out.timeStamp = timeStamp;
    out.connectionStatus = status;
    return out;
}

static V1_5::CellInfoGsm upgradeCellInfo(const V1_2::CellInfoGsm& info) {
    V1_5::CellInfoGsm out = {};
    out.cellIdentityGsm = upgradeCi(info.cellIdentityGsm);
    out.signalStrengthGsm = info.signalStrengthGsm;
    return out;
}

static V1_5::CellInfoWcdma upgradeCellInfo(const V1_2::CellInfoWcdma& info) {
    V1_5::CellInfoWcdma out = {};
    out.cellIdentityWcdma = upgradeCi(info.cellIdentityWcdma);
    out.signalStrengthWcdma = info.signalStrengthWcdma;
    return out;
}

static V1_5::CellInfoTdscdma upgradeCellInfo(const V1_2::CellInfoTdscdma& info) {
    V1_5::CellInfoTdscdma out = {};
    out.cellIdentityTdscdma = upgradeCi(info.cellIdentityTdscdma);
    out.signalStrengthTdscdma = info.signalStrengthTdscdma;
    return out;
}

static V1_5::CellInfoLte upgradeCellInfo(const V1_2::CellInfoLte& info) {
    V1_5::CellInfoLte out = {};
    out.cellIdentityLte = upgradeCi(info.cellIdentityLte);
    out.signalStrengthLte = info.signalStrengthLte;
    return out;
}

static V1_5::CellInfoNr upgradeCellInfo(const V1_4::CellInfoNr& info) {
    V1_5::CellInfoNr out = {};
    out.cellIdentityNr = upgradeCi(info.cellidentity);
    out.signalStrengthNr = info.signalStrength;
    return out;
}

static V1_2::CellInfoGsm upgradeCellInfo(const V1_0::CellInfoGsm& info) {
    V1_2::CellInfoGsm out = {};
    out.cellIdentityGsm = upgradeCi(info.cellIdentityGsm);
    out.signalStrengthGsm = info.signalStrengthGsm;
    return out;
}

static V1_2::CellInfoWcdma upgradeCellInfo(const V1_0::CellInfoWcdma& info) {
    V1_2::CellInfoWcdma out = {};
    out.cellIdentityWcdma = upgradeCi(info.cellIdentityWcdma);
    out.signalStrengthWcdma = upgradeSs(info.signalStrengthWcdma);
    return out;
}

static V1_2::CellInfoTdscdma upgradeCellInfo(const V1_0::CellInfoTdscdma& info) {
    V1_2::CellInfoTdscdma out = {};
    out.cellIdentityTdscdma = upgradeCi(info.cellIdentityTdscdma);
    out.signalStrengthTdscdma = upgradeSs(info.signalStrengthTdscdma);
    return out;
}

static V1_2::CellInfoLte upgradeCellInfo(const V1_0::CellInfoLte& info) {
    V1_2::CellInfoLte out = {};
    out.cellIdentityLte = upgradeCi(info.cellIdentityLte);
    out.signalStrengthLte = info.signalStrengthLte;
    return out;
}

static V1_2::CellInfoCdma upgradeCellInfo(const V1_0::CellInfoCdma& info) {
    V1_2::CellInfoCdma out = {};
    out.cellIdentityCdma = upgradeCi(info.cellIdentityCdma);
    out.signalStrengthCdma = info.signalStrengthCdma;
    out.signalStrengthEvdo = info.signalStrengthEvdo;
    return out;
}

static void appendCellInfos(const V1_2::CellInfo& info, std::vector<V1_5::CellInfo>& out) {
    const auto base = makeCellInfo(info.registered, info.timeStampType, info.timeStamp,
                                   info.connectionStatus);
    for (const auto& gsm : info.gsm) {
        auto ci = base;
        ci.ratSpecificInfo.gsm(upgradeCellInfo(gsm));
        out.push_back(ci);
    }
    for (const auto& cdma : info.cdma) {
        auto ci = base;
        ci.ratSpecificInfo.cdma(cdma);
        out.push_back(ci);
    }
    for (const auto& lte : info.lte) {
        auto ci = base;
        ci.ratSpecificInfo.lte(upgradeCellInfo(lte));
        out.push_back(ci);
    }
    for (const auto& wcdma : info.wcdma) {
        auto ci = base;
        ci.ratSpecificInfo.wcdma(upgradeCellInfo(wcdma));
        out.push_back(ci);
    }
    for (const auto& tdscdma : info.tdscdma) {
        auto ci = base;
        ci.ratSpecificInfo.tdscdma(upgradeCellInfo(tdscdma));
        out.push_back(ci);
    }
}

static V1_2::CellInfo upgradeCellInfo(const V1_0::CellInfo& info) {
    V1_2::CellInfo out = {};
    out.cellInfoType = info.cellInfoType;
    out.registered = info.registered;
    out.timeStampType = info.timeStampType;
    out.timeStamp = info.timeStamp;
    out.connectionStatus = info.registered ? V1_2::CellConnectionStatus::PRIMARY_SERVING
                                           : V1_2::CellConnectionStatus::NONE;
    out.gsm.resize(info.gsm.size());
    for (size_t i = 0; i < info.gsm.size(); i++) out.gsm[i] = upgradeCellInfo(info.gsm[i]);
    out.cdma.resize(info.cdma.size());
    for (size_t i = 0; i < info.cdma.size(); i++) out.cdma[i] = upgradeCellInfo(info.cdma[i]);
    out.lte.resize(info.lte.size());
    for (size_t i = 0; i < info.lte.size(); i++) out.lte[i] = upgradeCellInfo(info.lte[i]);
    out.wcdma.resize(info.wcdma.size());
    for (size_t i = 0; i < info.wcdma.size(); i++) out.wcdma[i] = upgradeCellInfo(info.wcdma[i]);
    out.tdscdma.resize(info.tdscdma.size());
    for (size_t i = 0; i < info.tdscdma.size(); i++) {
        out.tdscdma[i] = upgradeCellInfo(info.tdscdma[i]);
    }
    return out;
}

static void appendCellInfos(const V1_4::CellInfo& info, std::vector<V1_5::CellInfo>& out) {
    using Discr = V1_4::CellInfo::Info::hidl_discriminator;
    auto ci = makeCellInfo(info.isRegistered, V1_0::TimeStampType::UNKNOWN, 0,
                           info.connectionStatus);
    switch (info.info.getDiscriminator()) {
        case Discr::gsm:
            ci.ratSpecificInfo.gsm(upgradeCellInfo(info.info.gsm()));
            break;
        case Discr::cdma:
            ci.ratSpecificInfo.cdma(info.info.cdma());
            break;
        case Discr::wcdma:
            ci.ratSpecificInfo.wcdma(upgradeCellInfo(info.info.wcdma()));
            break;
        case Discr::tdscdma:
            ci.ratSpecificInfo.tdscdma(upgradeCellInfo(info.info.tdscdma()));
            break;
        case Discr::lte:
            ci.ratSpecificInfo.lte(upgradeCellInfo(info.info.lte().base));
            break;
        case Discr::nr:
            ci.ratSpecificInfo.nr(upgradeCellInfo(info.info.nr()));
            break;
        default:
            return;
    }
    out.push_back(ci);
}

static std::vector<aidl::CellInfo> toAidlCellInfos(const hidl_vec<V1_5::CellInfo>& infos) {
    std::vector<aidl::CellInfo> out;
    for (const auto& info : infos) {
        out.push_back(toAidl(info));
    }
    return out;
}

static hidl_vec<V1_5::CellInfo> upgradeCellInfos(const hidl_vec<V1_0::CellInfo>& infos) {
    std::vector<V1_5::CellInfo> out;
    for (const auto& info : infos) appendCellInfos(upgradeCellInfo(info), out);
    return hidl_vec<V1_5::CellInfo>(out);
}

static hidl_vec<V1_5::CellInfo> upgradeCellInfos(const hidl_vec<V1_2::CellInfo>& infos) {
    std::vector<V1_5::CellInfo> out;
    for (const auto& info : infos) appendCellInfos(info, out);
    return hidl_vec<V1_5::CellInfo>(out);
}

static hidl_vec<V1_5::CellInfo> upgradeCellInfos(const hidl_vec<V1_4::CellInfo>& infos) {
    std::vector<V1_5::CellInfo> out;
    for (const auto& info : infos) appendCellInfos(info, out);
    return hidl_vec<V1_5::CellInfo>(out);
}

std::vector<aidl::CellInfo> toAidlLegacy(const hidl_vec<V1_0::CellInfo>& infos) {
    return toAidlCellInfos(upgradeCellInfos(infos));
}

std::vector<aidl::CellInfo> toAidlLegacy(const hidl_vec<V1_2::CellInfo>& infos) {
    return toAidlCellInfos(upgradeCellInfos(infos));
}

std::vector<aidl::CellInfo> toAidlLegacy(const hidl_vec<V1_4::CellInfo>& infos) {
    return toAidlCellInfos(upgradeCellInfos(infos));
}

static std::string plmnOf(const aidl::CellIdentity& ci) {
    using Tag = aidl::CellIdentity::Tag;
    switch (ci.getTag()) {
        case Tag::gsm:
            return ci.get<Tag::gsm>().mcc + ci.get<Tag::gsm>().mnc;
        case Tag::wcdma:
            return ci.get<Tag::wcdma>().mcc + ci.get<Tag::wcdma>().mnc;
        case Tag::tdscdma:
            return ci.get<Tag::tdscdma>().mcc + ci.get<Tag::tdscdma>().mnc;
        case Tag::lte:
            return ci.get<Tag::lte>().mcc + ci.get<Tag::lte>().mnc;
        case Tag::nr:
            return ci.get<Tag::nr>().mcc + ci.get<Tag::nr>().mnc;
        default:
            return "";
    }
}

static aidl::RegStateResult toAidlRegState(V1_0::RegState regState, int32_t rat, int32_t reason,
                                           const V1_5::CellIdentity& cellIdentity) {
    V1_5::RegStateResult up = {};
    up.regState = regState;
    up.rat = static_cast<V1_4::RadioTechnology>(rat);
    up.reasonForDenial = static_cast<V1_5::RegistrationFailCause>(reason);
    up.cellIdentity = cellIdentity;
    auto out = toAidl(up);
    out.registeredPlmn = plmnOf(out.cellIdentity);
    return out;
}

aidl::RegStateResult toAidlLegacy(const V1_2::VoiceRegStateResult& res) {
    using T = aidl::AccessTechnologySpecificInfo;
    auto out = toAidlRegState(res.regState, res.rat, res.reasonForDenial,
                              upgradeCi(res.cellIdentity));
    out.accessTechnologySpecificInfo = T::make<T::Tag::cdmaInfo>(aidl::Cdma2000RegistrationInfo{
            .cssSupported = res.cssSupported,
            .roamingIndicator = res.roamingIndicator,
            .systemIsInPrl = res.systemIsInPrl,
            .defaultRoamingIndicator = res.defaultRoamingIndicator,
    });
    return out;
}

aidl::RegStateResult toAidlLegacy(const V1_0::VoiceRegStateResult& res) {
    V1_2::VoiceRegStateResult up = {};
    up.regState = res.regState;
    up.rat = res.rat;
    up.cssSupported = res.cssSupported;
    up.roamingIndicator = res.roamingIndicator;
    up.systemIsInPrl = res.systemIsInPrl;
    up.defaultRoamingIndicator = res.defaultRoamingIndicator;
    up.reasonForDenial = res.reasonForDenial;
    up.cellIdentity = upgradeCi(res.cellIdentity);
    return toAidlLegacy(up);
}

aidl::RegStateResult toAidlLegacy(const V1_2::DataRegStateResult& res) {
    return toAidlRegState(res.regState, res.rat, res.reasonDataDenied,
                          upgradeCi(res.cellIdentity));
}

aidl::RegStateResult toAidlLegacy(const V1_0::DataRegStateResult& res) {
    return toAidlRegState(res.regState, res.rat, res.reasonDataDenied,
                          upgradeCi(upgradeCi(res.cellIdentity)));
}

aidl::RegStateResult toAidlLegacy(const V1_4::DataRegStateResult& res) {
    using Discr = V1_4::DataRegStateResult::VopsInfo::hidl_discriminator;
    using T = aidl::AccessTechnologySpecificInfo;
    auto out = toAidlLegacy(res.base);
    if (res.vopsInfo.getDiscriminator() == Discr::lteVopsInfo) {
        out.accessTechnologySpecificInfo = T::make<T::Tag::eutranInfo>(aidl::EutranRegistrationInfo{
                .lteVopsInfo = toAidl(res.vopsInfo.lteVopsInfo()),
                .nrIndicators = toAidl(res.nrIndicators),
                .lteAttachResultType = aidl::EutranRegistrationInfo::AttachResultType::COMBINED,
        });
    } else if (out.rat == RadioTechnology::LTE || out.rat == RadioTechnology::LTE_CA) {
        out.accessTechnologySpecificInfo = T::make<T::Tag::eutranInfo>(aidl::EutranRegistrationInfo{
                .nrIndicators = toAidl(res.nrIndicators),
                .lteAttachResultType = aidl::EutranRegistrationInfo::AttachResultType::COMBINED,
        });
    }
    return out;
}

aidl::NetworkScanResult toAidlLegacy(const V1_1::NetworkScanResult& res) {
    V1_5::NetworkScanResult up = {};
    up.status = res.status;
    up.error = res.error;
    up.networkInfos = upgradeCellInfos(res.networkInfos);
    return toAidl(up);
}

aidl::NetworkScanResult toAidlLegacy(const V1_2::NetworkScanResult& res) {
    V1_5::NetworkScanResult up = {};
    up.status = res.status;
    up.error = res.error;
    up.networkInfos = upgradeCellInfos(res.networkInfos);
    return toAidl(up);
}

aidl::NetworkScanResult toAidlLegacy(const V1_4::NetworkScanResult& res) {
    V1_5::NetworkScanResult up = {};
    up.status = res.status;
    up.error = res.error;
    up.networkInfos = upgradeCellInfos(res.networkInfos);
    return toAidl(up);
}

std::vector<aidl::PhysicalChannelConfig> toAidlLegacy(
        const hidl_vec<V1_2::PhysicalChannelConfig>& cfgs) {
    std::vector<aidl::PhysicalChannelConfig> out;
    for (const auto& cfg : cfgs) {
        aidl::PhysicalChannelConfig aidlCfg = {};
        aidlCfg.status = aidl::CellConnectionStatus(cfg.status);
        aidlCfg.cellBandwidthDownlinkKhz = cfg.cellBandwidthDownlink;
        out.push_back(aidlCfg);
    }
    return out;
}

}  // namespace android::hardware::radio::compat
