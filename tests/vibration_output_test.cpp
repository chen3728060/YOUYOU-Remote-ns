#include "vibration.hpp"
#include "protocol.hpp"
#include <switch.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
struct Device {
    int sends = 0, binds = 0, failSends = 0, failBinds = 0;
    float low = 0, high = 0;
    std::array<HidVibrationValue, 2> motors{};
    std::array<bool, 2> mounted{true, true};
    std::array<int, 2> positions{HidVibrationDevicePosition_Left, HidVibrationDevicePosition_Right};
};
std::array<Device, 2> devices;
uint64_t generation = 1;
void require(bool value, const char *message) {
    if (!value) throw std::runtime_error(message);
}
void tick(int64_t now, int player = 0, uint32_t style = HidNpadStyleTag_NpadFullKey) {
    uu::vibration::tick(now, style, false, player);
}
int64_t start(int player = 0) {
    const auto now = uu::monotonicMs();
    uu::vibration::tick(now, HidNpadStyleTag_NpadFullKey, true, player);
    uu::vibration::submit({255, 128, player}, generation);
    uu::vibration::tick(uu::monotonicMs(), HidNpadStyleTag_NpadFullKey, true, player);
    require(devices[player].low > 0 && devices[player].high > 0, "rumble starts");
    return uu::monotonicMs();
}
bool silent(int player = 0) { return devices[player].low == 0 && devices[player].high == 0; }
bool near(float actual, float expected) { return std::abs(actual - expected) < 0.0001f; }

void resetDevices() {
    uu::vibration::endSession();
    tick(uu::monotonicMs(), 0, 0);
    tick(uu::monotonicMs(), 1, 0);
    devices = {};
}

void routing() {
    resetDevices();
    auto &pad = devices[0];
    std::swap(pad.positions[0], pad.positions[1]);
    start();
    require(pad.motors[0].amp_low == 0 && near(pad.motors[0].amp_high, uu::vibration::amplitude(128, 60)),
            "right frequency follows reported position, not handle order");
    require(near(pad.motors[1].amp_low, .48f) && pad.motors[1].amp_high == 0,
            "left frequency follows reported position");
    require(pad.motors[1].freq_low == 160.f && pad.motors[0].freq_high == 320.f, "mapped frequencies");
    start(1);
    require(devices[1].motors[0].amp_low > 0 && devices[1].motors[0].amp_high == 0 &&
            pad.motors[0].amp_low == 0, "players do not share routing");

    resetDevices();
    pad.mounted[0] = false;
    start();
    require(pad.motors[0].amp_low == 0 && pad.motors[0].amp_high == 0 &&
            pad.motors[1].amp_low > 0 && pad.motors[1].amp_high > 0, "remaining device receives both bands");

    resetDevices();
    pad.positions[0] = HidVibrationDevicePosition_None;
    start();
    require(pad.motors[0].amp_low > 0 && pad.motors[0].amp_high > 0 &&
            pad.motors[1].amp_low > 0 && pad.motors[1].amp_high > 0, "unknown position uses combined output");

    resetDevices();
    const auto now = uu::monotonicMs();
    const auto single = HidNpadStyleTag_NpadJoyLeft;
    uu::vibration::tick(now, single, true);
    uu::vibration::submit({96, 128, 0}, generation);
    uu::vibration::tick(uu::monotonicMs(), single, true);
    require(pad.motors[0].amp_low > 0 && pad.motors[0].amp_high > 0 &&
            pad.motors[1].amp_low == 0 && pad.motors[1].amp_high == 0, "single Joy-Con receives both bands");
}

void timing() {
    resetDevices();
    const auto style = HidNpadStyleTag_NpadFullKey;
    uu::vibration::tick(uu::monotonicMs(), style, true);
    uu::vibration::submit({255, 0, 0}, generation);
    uu::vibration::submit({0, 0, 0}, generation);
    auto now = uu::monotonicMs();
    uu::vibration::tick(now, style, true);
    require(devices[0].low > 0 && silent(1), "short collision is played once on its player");
    uu::vibration::tick(now + 29, style, true);
    require(!silent(), "short collision is held for 30 ms");
    uu::vibration::tick(now + 30, style, true);
    require(silent(), "short collision expires");

    uu::vibration::submit({255, 0, 0}, generation);
    uu::vibration::submit({0, 0, 0}, generation);
    now = uu::monotonicMs();
    uu::vibration::tick(now, style, true);
    uu::vibration::submit({0, 180, 0}, generation);
    uu::vibration::tick(now + 1, style, true);
    require(devices[0].low == 0 && devices[0].high > 0, "fresh nonzero immediately replaces synthetic pulse");
    uu::vibration::submit({0, 0, 0}, generation);
    uu::vibration::tick(now + 2, style, true);
    require(silent(), "ordinary stop is not extended");

    uu::vibration::submit({255, 0, 0}, generation);
    uu::vibration::submit({0, 0, 0}, generation);
    uu::vibration::tick(now + 3, style, false);
    uu::vibration::submit({255, 0, 0}, generation);
    uu::vibration::tick(now + 4, style, true);
    require(silent(), "menu clears queued pulses and drops commands until gameplay resumes");

    uu::vibration::submit({255, 0, 0}, generation);
    uu::vibration::setPeerGeneration(++generation);
    uu::vibration::tick(now + 5, style, true);
    uu::vibration::submit({255, 0, 0}, generation - 1);
    uu::vibration::tick(now + 6, style, true);
    require(silent(), "old generation cannot replay after reconnect");
    uu::vibration::submit({80, 0, 0}, generation);
    uu::vibration::tick(now + 7, style, true);
    require(!silent(), "new session accepts feedback");
    uu::vibration::tick(uu::monotonicMs() + uu::vibration::kDefaultHoldMs + 1, style, true);
    require(silent(), "stale sustained feedback times out");
}

void previews() {
    resetDevices();
    using uu::vibration::Preview;
    using uu::vibration::PreviewAvailability;
    const auto style = HidNpadStyleTag_NpadFullKey;
    const auto now = uu::monotonicMs();
    auto previewTick = [=](int delta) { uu::vibration::tick(now + delta, style, false, 0, true); };
    previewTick(0);
    require(uu::vibration::previewAvailability() == PreviewAvailability::Separate, "preview discovers left and right");
    uu::vibration::startPreview(Preview::Pulse, now);
    previewTick(0); require(!silent(), "pulse starts");
    previewTick(70); require(silent(), "pulse gap");
    previewTick(160); require(!silent(), "second pulse");
    previewTick(230); require(silent(), "second gap");
    previewTick(320); require(!silent(), "third pulse");
    previewTick(390); require(silent(), "third pulse ends");
    uu::vibration::startPreview(Preview::Heavy, now + 391);
    previewTick(391); require(devices[0].low > 0, "heavy preview starts");
    uu::vibration::startPreview(Preview::Light, now + 392);
    previewTick(392); require(devices[0].low == 0 && devices[0].high > 0, "new preview replaces active preview");
    uu::vibration::tick(now + 393, style, false);
    require(silent(), "leaving preview stops it");
    previewTick(394); require(silent(), "reopening page does not replay it");
    uu::vibration::startPreview(Preview::Right, now + 395);
    previewTick(395); require(devices[0].high > 0, "right preview starts");
    uu::vibration::setStrength(0);
    previewTick(396); require(silent(), "disabled strength stops preview");
    uu::vibration::setStrength(60);
    previewTick(397); require(silent(), "turning strength back on does not replay");

    resetDevices();
    devices[0].mounted[1] = false;
    const auto offline = uu::monotonicMs();
    uu::vibration::tick(offline, style, false, 0, true);
    require(uu::vibration::previewAvailability() == PreviewAvailability::Combined, "single actuator can preview combined effects");
    uu::vibration::startPreview(Preview::Left, offline);
    uu::vibration::tick(offline + 1, style, false, 0, true);
    require(silent(), "single actuator cannot preview a side");
    uu::vibration::startPreview(Preview::Burst, offline + 2);
    uu::vibration::tick(offline + 2, style, false, 0, true);
    require(!silent(), "burst preview works without streaming");
    uu::vibration::tick(offline + 3, 0, false, 0, true);
    require(silent(), "disconnect stops local preview");
    uu::vibration::tick(offline + 4, style, false, 0, true);
    require(silent(), "reconnect does not restart local preview");
}
}

Result hidInitializeVibrationDevices(HidVibrationDeviceHandle *handles, int count,
                                    HidNpadIdType id, HidNpadStyleTag) {
    const int player = id == HidNpadIdType_Handheld ? 0 : int(id);
    auto &device = devices.at(player);
    ++device.binds;
    if (device.failBinds > 0) { --device.failBinds; return -1; }
    for (int i = 0; i < count; ++i) handles[i] = {player, i};
    return 0;
}
Result hidIsVibrationDeviceMounted(HidVibrationDeviceHandle handle, bool *mounted) {
    *mounted = devices.at(handle.player).mounted.at(handle.slot);
    return 0;
}
Result hidGetVibrationDeviceInfo(HidVibrationDeviceHandle handle, HidVibrationDeviceInfo *info) {
    *info = {HidVibrationDeviceType_LinearResonantActuator,
             uint32_t(devices.at(handle.player).positions.at(handle.slot))};
    return 0;
}
Result hidSendVibrationValues(const HidVibrationDeviceHandle *handles,
                              const HidVibrationValue *values, int count) {
    auto &device = devices.at(handles[0].player);
    ++device.sends;
    if (device.failSends > 0) { --device.failSends; return -1; }
    for (int i = 0; i < count; ++i) device.motors.at(handles[i].slot) = values[i];
    device.low = std::max(device.motors[0].amp_low, device.motors[1].amp_low);
    device.high = std::max(device.motors[0].amp_high, device.motors[1].amp_high);
    return 0;
}

int main() {
    try {
        uu::vibration::setStrength(60);
        auto now = start();
        uu::vibration::stop();
        require(silent(), "normal stop");
        auto sends = devices[0].sends;
        tick(now + 1);
        require(devices[0].sends == sends, "successful stop does not repeat HID writes");
        uu::vibration::endSession();

        now = start();
        devices[0].failSends = 1;
        uu::vibration::stop();
        require(!silent(), "failed stop leaves mock hardware running");
        tick(now + 1);
        require(silent(), "failed stop is retried on the next tick");
        uu::vibration::endSession();

        now = start();
        devices[0].failSends = 3;
        uu::vibration::stop();
        tick(now + 1);
        require(!silent(), "consecutive failures remain pending");
        tick(now + 2);
        require(silent(), "retries continue until the zero output succeeds");
        uu::vibration::endSession();

        now = start();
        devices[0].failSends = 1;
        uu::vibration::stop();
        tick(now + 1, 0, 0);
        tick(now + 2);
        require(silent(), "stop remains pending while the controller has no style");
        uu::vibration::endSession();

        now = start();
        devices[0].failSends = 1;
        uu::vibration::endSession();
        devices[0].failBinds = 2;
        tick(now + 1);
        require(!silent(), "rebind failure does not discard pending stop");
        const auto binds = devices[0].binds;
        tick(now + 999);
        require(devices[0].binds == binds, "existing rebind backoff is respected");
        tick(now + 1001);
        require(silent(), "session end stop recovers after the rebind backoff");

        now = start();
        start(1);
        devices[1].failSends = 1;
        uu::vibration::stop();
        require(silent(0) && !silent(1), "players have independent stop results");
        sends = devices[0].sends;
        tick(now + 1, 0);
        tick(now + 1, 1);
        require(silent(0) && silent(1), "second player stop retries");
        require(devices[0].sends == sends, "second player retry does not resend to first player");
        routing();
        timing();
        previews();
        uu::vibration::shutdown();
        std::cout << "PASS: HD rumble routing, short pulses, previews, two-player isolation and HID stop retries\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
