#pragma once

#include "dispatch-localization.h"
#include "ambient-dispatch.h"
#include "police-radio-events.h"

#include <array>
#include <deque>
#include <string>
#include <string_view>

namespace radio_subtitles {

enum class PoliceSpeaker {
    Officer,
    Dispatch,
    Air,
};

struct PoliceDisplayLine {
    const char* text = nullptr;
    float opacity = 0.0f;
    SubtitleTextRanges variables{};
    PoliceSpeaker speaker = PoliceSpeaker::Officer;
    bool ambient = false;
    float backgroundOpacity = DEFAULT_AMBIENT_OPACITY / 100.f;
};

using PoliceDisplay = std::array<PoliceDisplayLine, 4>;

const char* policeCaptionFor(const char* name);
DispatchText formatPoliceCaption(PoliceSpeaker speaker, DispatchText text);

class PoliceSubtitles {
public:
    void poll(std::uintptr_t gameBase, ULONGLONG now, ULONGLONG resumeAfter, bool wanted,
              bool showAmbient = true, int ambientOpacity = DEFAULT_AMBIENT_OPACITY);
    void discardPending(const char* reason = "overlay-blocked");
    void clear();
    PoliceDisplay display(ULONGLONG now) const;

private:
    struct Caption {
        DispatchText content;
        ULONGLONG startedAt = 0;
        std::uint32_t durationMs = 0;
        PoliceSpeaker speaker = PoliceSpeaker::Officer;
        std::uint64_t sequence = 0;
    };

    void queueCaption(PoliceSpeaker speaker, DispatchText text, std::uint64_t sequence,
                      ULONGLONG startedAt, std::uint32_t durationMs, ULONGLONG now);
    void showNextCaption(ULONGLONG now);

    ReadPoliceEvents readEvents_ = nullptr;
    ReadPoliceDispatchEvents readDispatchEvents_ = nullptr;
    ReportPoliceWanted reportWanted_ = nullptr;
    std::uint64_t lastSequence_ = 0;
    std::uint64_t lastDispatchSequence_ = 0;
    ULONGLONG pursuitStartedAt_ = 0;
    ULONGLONG pursuitUntil_ = 0;
    ULONGLONG historyFadeAt_ = 0;
    ULONGLONG nextCaptionAt_ = 0;
    float ambientAlpha_ = DEFAULT_AMBIENT_OPACITY / 100.f;
    Caption ambient_{};
    ULONGLONG ambientFadeAt_ = 0;
    std::deque<Caption> pending_;
    std::array<Caption, 3> captions_{};
};

}
