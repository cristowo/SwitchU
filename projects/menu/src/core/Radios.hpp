#pragma once
// Wi-Fi and Bluetooth as the console really has them. The set:sys flags alone
// are only what is saved: the radio stayed on (PoloNX/SwitchU 33a2ce2).
#include "DebugLog.hpp"

#include <switch.h>

namespace switchu::radios {

class NifmSystemSession {
public:
    ~NifmSystemSession() {
        serviceClose(&m_general);
        serviceClose(&m_static);
    }

    Result open() {
        Result rc = smGetService(&m_static, "nifm:s");
        if (R_SUCCEEDED(rc))
            rc = serviceConvertToDomain(&m_static);
        if (R_SUCCEEDED(rc)) {
            const u64 reserved = 0;
            serviceAssumeDomain(&m_static);
            rc = serviceDispatchIn(&m_static, 5, reserved,
                .in_send_pid = true,
                .out_num_objects = 1,
                .out_objects = &m_general,
            );
        }
        return rc;
    }

    Result getWirelessCommunicationEnabled(bool* out) {
        u8 value = 0;
        serviceAssumeDomain(&m_general);
        Result rc = serviceDispatchOut(&m_general, 17, value);
        if (R_SUCCEEDED(rc) && out)
            *out = (value & 1) != 0;
        return rc;
    }

    Result setWirelessCommunicationEnabled(bool enabled) {
        const u8 value = enabled ? 1 : 0;
        serviceAssumeDomain(&m_general);
        return serviceDispatchIn(&m_general, 16, value);
    }

private:
    Service m_static{};
    Service m_general{};
};

inline bool wifiOn() {
    bool on = true;
    NifmSystemSession session;
    if (R_FAILED(session.open()) || R_FAILED(session.getWirelessCommunicationEnabled(&on)))
        setsysGetWirelessLanEnableFlag(&on);
    return on;
}

inline Result setWifi(bool on) {
    NifmSystemSession session;
    Result rc = session.open();
    if (R_SUCCEEDED(rc))
        rc = session.setWirelessCommunicationEnabled(on);
    const Result savedRc = setsysSetWirelessLanEnableFlag(on);
    DebugLog::log("[radio] wifi=%d live=0x%X saved=0x%X", on ? 1 : 0, rc, savedRc);
    return R_FAILED(rc) ? rc : savedRc;
}

inline bool bluetoothOn() {
    bool on = true;
    Result rc = btmsysInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = btmsysGetRadioOnOff(&on);
        btmsysExit();
    }
    if (R_FAILED(rc))
        setsysGetBluetoothEnableFlag(&on);
    return on;
}

inline Result setBluetooth(bool on) {
    Result rc = btmsysInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = on ? btmsysEnableRadio() : btmsysDisableRadio();
        btmsysExit();
    }
    const Result savedRc = setsysSetBluetoothEnableFlag(on);
    DebugLog::log("[radio] bluetooth=%d live=0x%X saved=0x%X", on ? 1 : 0, rc, savedRc);
    return R_FAILED(rc) ? rc : savedRc;
}

} // namespace switchu::radios
