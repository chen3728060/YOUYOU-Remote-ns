#include "vibration.hpp"
#include "diagnostics.hpp"
#include "protocol.hpp"
#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace uu::vibration {
namespace {
constexpr float kMaxAmplitude = .8f;
constexpr int64_t kShortPulseMs = 30;

struct Input {
    bool allowed = false;
    Rumble latest, pending, pulse;
    int64_t updatedAt = 0, pendingAt = 0, pulseUntil = 0;
};
std::mutex inputMutex;
std::array<Input, 2> inputs{};
uint64_t peerGeneration = 1;
uint32_t sessionMessages = 0;
int64_t sessionMaxIntervalMs = 0;
std::atomic<int> strengthPercent{kDefaultStrength};
std::atomic<int> holdMs{kDefaultHoldMs};
std::atomic<bool> stopped{false};

bool nonzero(Rumble rumble) {
    return rumble.left != 0 || rumble.right != 0;
}

Rumble takeInput(int index, bool allowed, bool active, int64_t now, int hold) {
    std::lock_guard lock(inputMutex);
    auto &input = inputs[index];
    if (!allowed) {
        input = {};
        return {};
    }
    input.allowed = true;
    const Rumble latest = effective(input.latest, input.updatedAt, now, true, hold);
    if (nonzero(latest)) {
        input.pulseUntil = 0;
    } else if (!active && !nonzero(input.latest) && input.pendingAt > 0 &&
               now - input.pendingAt <= hold) {
        input.pulse = input.pending;
        input.pulseUntil = now + kShortPulseMs;
    }
    input.pendingAt = 0;
    return now < input.pulseUntil ? input.pulse : latest;
}

int clampLevel(double value) {
    if (!std::isfinite(value)) return 0;
    return int(std::clamp(value, 0., 255.));
}

std::optional<Rumble> parseObject(const Json &json) {
    if (!json.is_object()) return std::nullopt;
    const auto action = json.find("action");
    if (action == json.end() || !action->is_string() || action->get_ref<const std::string &>() != "gpd_vibration")
        return std::nullopt;
    const auto index = json.find("index");
    if (index != json.end() && (!index->is_number_integer() || *index < 0 || *index > 1)) return std::nullopt;
    const auto left = json.find("left_motor"), right = json.find("right_motor");
    const bool hasLeft = left != json.end() && left->is_number();
    const bool hasRight = right != json.end() && right->is_number();
    if (!hasLeft && !hasRight) return std::nullopt;
    Rumble rumble;
    if(index!=json.end())rumble.index=index->get<int>();
    if (hasLeft) rumble.left = clampLevel(left->get<double>());
    if (hasRight) rumble.right = clampLevel(right->get<double>());
    return rumble;
}

#ifdef __SWITCH__
// Nonzero output is re-sent so a dropped HID write cannot leave a stale level.
constexpr int64_t kRefreshMs = 250;

struct Binding {
    HidNpadIdType id;
    HidNpadStyleTag style;
    int count;
    const char *name;
};

std::optional<Binding> bindingFor(uint32_t styleSet, int index) {
    if (styleSet & HidNpadStyleTag_NpadHandheld)
        return Binding{HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld, 2, "handheld"};
    if (styleSet & HidNpadStyleTag_NpadFullKey)
        return Binding{HidNpadIdType(index), HidNpadStyleTag_NpadFullKey, 2, "fullkey"};
    if (styleSet & HidNpadStyleTag_NpadJoyDual)
        return Binding{HidNpadIdType(index), HidNpadStyleTag_NpadJoyDual, 2, "joydual"};
    if (styleSet & HidNpadStyleTag_NpadJoyLeft)
        return Binding{HidNpadIdType(index), HidNpadStyleTag_NpadJoyLeft, 1, "joyleft"};
    if (styleSet & HidNpadStyleTag_NpadJoyRight)
        return Binding{HidNpadIdType(index), HidNpadStyleTag_NpadJoyRight, 1, "joyright"};
    return std::nullopt;
}

// Main-thread only.
struct Output {
    HidVibrationDeviceHandle handles[2]{};
    int count = 0;
    uint32_t boundStyle = 0;
    uint32_t failedStyle = 0;
    int64_t retryAt = 0;
    int64_t probeAt = 0;
    int available = 0, sentTo = 0;
    int left = -1, right = -1;
    unsigned topology = 0;
    float sentLow = 0, sentHigh = 0;
    int64_t sentAt = 0;
    bool active = false, stopPending = false;

    PreviewAvailability availability() const {
        if (!count || !available) return PreviewAvailability::Unavailable;
        return left >= 0 && right >= 0 ? PreviewAvailability::Separate : PreviewAvailability::Combined;
    }

    void probe(int64_t now) {
        if (now < probeAt) return;
        probeAt = now + kRefreshMs;
        const int previous = available, previousLeft = left, previousRight = right;
        available = 0;
        left = right = -1;
        for (int i = 0; i < count; ++i) {
            bool mounted = true;
            const bool mountKnown = R_SUCCEEDED(hidIsVibrationDeviceMounted(handles[i], &mounted));
            if (mountKnown && !mounted) continue;
            HidVibrationDeviceInfo info{};
            const bool identified = R_SUCCEEDED(hidGetVibrationDeviceInfo(handles[i], &info));
            if (!mountKnown && !identified) continue;
            if (identified && info.type != HidVibrationDeviceType_LinearResonantActuator) continue;
            available |= 1 << i;
            if (identified && info.position == HidVibrationDevicePosition_Left) left = i;
            if (identified && info.position == HidVibrationDevicePosition_Right) right = i;
        }
        if (available != previous || left != previousLeft || right != previousRight) {
            ++topology;
            stopPending |= active;
        }
    }

    bool send(float low, float high, int64_t now) {
        if (!count || !available) return false;
        const bool separate = availability() == PreviewAvailability::Separate;
        HidVibrationDeviceHandle targets[2];
        HidVibrationValue values[2];
        int size = 0;
        for (int i = 0; i < count; ++i) {
            if (!(available & (1 << i))) continue;
            targets[size] = handles[i];
            values[size++] = {separate && i != left ? 0.f : low, 160.f,
                              separate && i != right ? 0.f : high, 320.f};
        }
        if (R_FAILED(hidSendVibrationValues(targets, values, size))) {
            count = 0;
            boundStyle = 0;
            return false;
        }
        sentLow = low;
        sentHigh = high;
        sentTo = available;
        sentAt = now;
        active = low > 0 || high > 0;
        return true;
    }

    void silence(int64_t now) {
        if (active) stopPending = !send(0, 0, now);
    }

    bool bind(uint32_t styleSet, int64_t now, int index) {
        const auto binding = bindingFor(styleSet,index);
        if (!binding) return false;
        const uint32_t style = uint32_t(binding->style);
        if (count && boundStyle == style) {
            probe(now);
            return true;
        }
        if (failedStyle == style && now < retryAt) return false;
        silence(now);
        count = 0;
        boundStyle = 0;
        for (int wanted = binding->count; wanted >= 1; --wanted) {
            if (R_SUCCEEDED(hidInitializeVibrationDevices(handles, wanted, binding->id, binding->style))) {
                count = wanted;
                break;
            }
        }
        if (!count) {
            if (failedStyle != style) {
                char line[64];
                std::snprintf(line, sizeof line, "vibration-bind-failed-%s", binding->name);
                diagnostic(line);
            }
            failedStyle = style;
            retryAt = now + 1000;
            return false;
        }
        boundStyle = style;
        failedStyle = 0;
        probeAt = now;
        probe(now);
        char line[64];
        std::snprintf(line, sizeof line, "vibration-bind-style-%s-handles-%d", binding->name, count);
        diagnostic(line);
        return true;
    }

    void apply(uint32_t styleSet, float low, float high, int64_t now, int index) {
        const bool wantOn = low > 0 || high > 0;
        if (!wantOn && !active) return;
        const uint32_t previousStyle = boundStyle;
        if (!bind(styleSet, now,index)) return;
        const bool rebound = boundStyle != previousStyle;
        if (stopPending) {
            silence(now);
            if (stopPending && bind(styleSet, now,index)) silence(now);
            if (stopPending || !wantOn) return;
        }
        if (!rebound && available == sentTo && low == sentLow && high == sentHigh &&
            (!wantOn || now - sentAt < kRefreshMs))
            return;
        if (send(low, high, now)) return;
        if (bind(styleSet, now,index)) {
            if (stopPending) silence(now);
            if (!stopPending && (wantOn || active)) send(low, high, now);
        }
        if (!wantOn && active) stopPending = true;
    }

    void unbind(int64_t now) {
        silence(now);
        count = 0;
        boundStyle = failedStyle = 0;
        if (available) ++topology;
        available = 0;
        left = right = -1;
    }
};

std::array<Output, 2> outputs;
std::array<uint32_t, 2> previousStyles{};

struct PreviewPattern {
    Rumble rumble;
    int on, gap, repeats;
};
constexpr PreviewPattern patterns[] = {
    {{160, 0}, 180, 0, 1},
    {{0, 160}, 180, 0, 1},
    {{220, 50}, 350, 0, 1},
    {{0, 90}, 220, 0, 1},
    {{255, 180}, 60, 0, 1},
    {{150, 100}, 70, 90, 3},
};
struct PlayingPreview {
    Preview effect;
    int64_t startedAt;
    unsigned topology;
};
std::optional<PlayingPreview> preview;

Rumble previewValue(int64_t now, const Output &output) {
    if (!preview) return {};
    if (preview->topology != output.topology || output.availability() == PreviewAvailability::Unavailable) {
        preview.reset();
        return {};
    }
    const auto &pattern = patterns[static_cast<int>(preview->effect)];
    const int cycle = pattern.on + pattern.gap;
    const int64_t elapsed = now - preview->startedAt;
    if (elapsed >= cycle * pattern.repeats - pattern.gap) {
        preview.reset();
        return {};
    }
    return elapsed >= 0 && elapsed % cycle < pattern.on ? pattern.rumble : Rumble{};
}
#endif
} // namespace

std::optional<Rumble> parse(const uint8_t *data, size_t size) noexcept {
    if (!data || size < 2 || size > kMaxMessageBytes || data[0] != '{') return std::nullopt;
    if (std::memchr(data, 0, size)) return std::nullopt;
    const char *text = reinterpret_cast<const char *>(data);
    const char needle[] = "gpd_vibration";
    if (std::search(text, text + size, needle, needle + sizeof needle - 1) == text + size) return std::nullopt;
    try {
        return parseObject(Json::parse(text, text + size, nullptr, false));
    } catch (...) {
        return std::nullopt;
    }
}

float amplitude(int level, int strength) noexcept {
    const float value = std::clamp(level, 0, 255) / 255.f * std::clamp(strength, 0, 100) / 100.f * kMaxAmplitude;
    return std::clamp(value, 0.f, 1.f);
}

Rumble effective(Rumble latest, int64_t lastUpdateMs, int64_t nowMs, bool allowed, int hold) noexcept {
    if (!allowed || lastUpdateMs <= 0 || nowMs - lastUpdateMs > hold) return {};
    return latest;
}

void setPeerGeneration(uint64_t generation) noexcept {
    std::lock_guard lock(inputMutex);
    if (generation != peerGeneration) {
        peerGeneration = generation;
        inputs = {};
    }
}

void submit(Rumble rumble, uint64_t generation) noexcept {
    if (rumble.index < 0 || rumble.index >= int(inputs.size())) return;
    bool first;
    {
        std::lock_guard lock(inputMutex);
        auto &input = inputs[rumble.index];
        if (!input.allowed || generation != peerGeneration || stopped.load(std::memory_order_relaxed)) return;
        const int64_t now = monotonicMs();
        if (input.updatedAt > 0)
            sessionMaxIntervalMs = std::max(sessionMaxIntervalMs, now - input.updatedAt);
        rumble.left = std::clamp(rumble.left, 0, 255);
        rumble.right = std::clamp(rumble.right, 0, 255);
        input.latest = rumble;
        input.updatedAt = now;
        if (nonzero(rumble)) {
            input.pending = rumble;
            input.pendingAt = now;
        }
        first = sessionMessages++ == 0;
    }
    if (first) diagnostic("vibration-first-message");
}

void setStrength(int percent) noexcept {
    strengthPercent.store(std::clamp(percent, 0, 100), std::memory_order_relaxed);
}

int strength() noexcept {
    return strengthPercent.load(std::memory_order_relaxed);
}

void setHoldMs(int ms) noexcept {
    holdMs.store(std::clamp(ms, kMinHoldMs, kMaxHoldMs), std::memory_order_relaxed);
}

void startPreview(Preview effect, int64_t nowMs) noexcept {
#ifdef __SWITCH__
    const auto availability = previewAvailability();
    if (!strength() || availability == PreviewAvailability::Unavailable) return;
    if ((effect == Preview::Left || effect == Preview::Right) &&
        availability != PreviewAvailability::Separate) return;
    preview = PlayingPreview{effect, nowMs, outputs[0].topology};
#else
    (void)effect;
    (void)nowMs;
#endif
}

PreviewAvailability previewAvailability() noexcept {
#ifdef __SWITCH__
    return outputs[0].availability();
#else
    return PreviewAvailability::Unavailable;
#endif
}

void tick(int64_t nowMs, uint32_t styleSet, bool allowed, int index, bool previewAllowed) noexcept {
    const int percent = strength();
    const bool enabled = percent > 0 && !stopped.load(std::memory_order_relaxed);
    const int hold = holdMs.load(std::memory_order_relaxed);
#ifdef __SWITCH__
    auto &output = outputs[index];
    const bool changed = previousStyles[index] && previousStyles[index] != styleSet;
    previousStyles[index] = styleSet;
    if (index == 0 && (!previewAllowed || changed || !enabled)) preview.reset();
    if (!styleSet) {
        takeInput(index, false, false, nowMs, hold);
        output.unbind(nowMs);
        return;
    }
    if (changed) output.unbind(nowMs);
    const bool localPreview = index == 0 && previewAllowed && enabled;
    Rumble target = takeInput(index, allowed && enabled && !changed && !localPreview, output.active, nowMs, hold);
    if (localPreview) {
        output.bind(styleSet, nowMs, index);
        target = previewValue(nowMs, output);
    }
    output.apply(styleSet, amplitude(target.left, percent), amplitude(target.right, percent), nowMs, index);
#else
    (void)previewAllowed;
    takeInput(index, allowed && enabled && styleSet, false, nowMs, hold);
#endif
}

void stop() noexcept {
    {
        std::lock_guard lock(inputMutex);
        inputs = {};
    }
#ifdef __SWITCH__
    preview.reset();
    const int64_t now = monotonicMs();
    for (auto &output : outputs) output.silence(now);
#endif
}

void endSession() noexcept {
    stop();
    uint32_t messages;
    int64_t maxInterval;
    {
        std::lock_guard lock(inputMutex);
        messages = sessionMessages;
        maxInterval = sessionMaxIntervalMs;
        sessionMessages = 0;
        sessionMaxIntervalMs = 0;
    }
    if (!messages) return;
    char line[96];
    std::snprintf(line, sizeof line, "vibration-session-messages-%u-max-interval-ms-%lld", unsigned(messages),
                  (long long)maxInterval);
    diagnostic(line);
}

void shutdown() noexcept {
    stopped.store(true, std::memory_order_relaxed);
    endSession();
}
} // namespace uu::vibration
