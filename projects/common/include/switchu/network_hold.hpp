#pragma once
// Keeps the console's Wi-Fi up while music streams. A background service is no
// one to nifm: during a game that does not use the network nothing asks for the
// connection, and the console drops it about a minute in ("Network interface is
// not configured"). A submitted request is that ask. (The same file is in Switify.)
#include <switch.h>

class NetworkHold {
public:
    // Called every loop: true while playing, false when paused or stopped.
    void want(bool on) {
        if (on == m_held) return;
        if (on) {
            if (!m_ready) {
                if (R_FAILED(nifmInitialize(NifmServiceType_User))) return;
                m_ready = true;
            }
            if (R_FAILED(nifmCreateRequest(&m_request, true))) return;
            if (R_FAILED(nifmRequestSubmit(&m_request))) {
                nifmRequestClose(&m_request);
                return;
            }
        } else {
            nifmRequestCancel(&m_request);
            nifmRequestClose(&m_request);
        }
        m_held = on;
    }
    bool held() const { return m_held; }
    // For the log: 3 is Available (the console keeps the connection for it).
    int state() {
        NifmRequestState s = NifmRequestState_Invalid;
        if (m_held) nifmGetRequestState(&m_request, &s);
        return static_cast<int>(s);
    }
    ~NetworkHold() {
        want(false);
        if (m_ready) nifmExit();
    }

private:
    NifmRequest m_request{};
    bool m_held = false;
    bool m_ready = false;
};
