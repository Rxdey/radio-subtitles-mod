#include "police-subtitles.h"
#include "language.h"
#include "police-replies.h"
#include "police-runtime.h"
#include "dispatch-missing.h"
#include "vicehook-api.h"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <utility>

namespace radio_subtitles {
namespace {

constexpr ULONGLONG QUIET_AFTER_PLAYBACK_MS = 2800;
constexpr ULONGLONG MIN_CAPTION_INTERVAL_MS = 950;
constexpr ULONGLONG DISPATCH_DISPLAY_DELAY_MS = 300;
constexpr ULONGLONG MAX_QUEUE_WAIT_MS = 4800;
constexpr ULONGLONG WANTED_POLL_TOLERANCE_MS = 200;
constexpr ULONGLONG AFTER_WANTED_MS = 2500;
constexpr std::size_t MAX_PENDING_CAPTIONS = 6;
constexpr ULONGLONG FADE_MS = 1350;
constexpr ULONGLONG AMBIENT_FADE_MS = 800;
constexpr ULONGLONG MAX_EVENT_DELAY_MS = 1400;

// 空警和地面警员共用指纹事件序号，日志保留原始通道，另记显示角色。
const char* speakerName(PoliceSpeaker speaker) {
    return speaker == PoliceSpeaker::Dispatch ? "dispatch" : "officer";
}

std::string_view airPrefix(std::string_view label) {
    for (std::string_view prefix : {"air_unit_one_", "air_unit_two_", "air_unit_gen_"}) {
        if (label.starts_with(prefix)) return prefix;
    }
    return {};
}

void logCaptionEvent(PoliceSpeaker speaker, std::uint64_t sequence, ULONGLONG startedAt,
                     ULONGLONG now, const char* result) {
    if (!police_runtime::diagnostics()) return;
    char message[192]{};
    std::snprintf(message, sizeof(message),
        "[PoliceSubtitle] source=%s seq=%llu start=%llu tick=%llu result=%s role=%s",
        speakerName(speaker), sequence, startedAt, now, result,
        speaker == PoliceSpeaker::Air ? "air" : speakerName(speaker));
    logLine(message);
}

void advanceSequence(PoliceSpeaker speaker, std::uint64_t& previous, std::uint64_t sequence, ULONGLONG now) {
    if (police_runtime::diagnostics() && previous && sequence > previous + 1) {
        char message[192]{};
        std::snprintf(message, sizeof(message),
            "[PoliceSubtitle] source=%s tick=%llu result=reader-gap first=%llu last=%llu",
            speakerName(speaker), now, previous + 1, sequence - 1);
        logLine(message);
    }
    previous = sequence;
}

HMODULE findEventModule(std::uintptr_t gameBase) {
    void* address = nullptr;
    MEMORY_BASIC_INFORMATION info{};
    if (!gameBase ||
        !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(gameBase + XAPU_ENQUEUE_IMPORT),
                           &address, sizeof(address), nullptr) ||
        !address || !VirtualQuery(address, &info, sizeof(info)) || info.Type != MEM_IMAGE) {
        return nullptr;
    }
    return static_cast<HMODULE>(info.AllocationBase);
}

}

const char* policeCaptionFor(const char* name) {
    if (!name) {
        return nullptr;
    }
    struct Summary { std::string_view prefix; const char* zh; const char* en; };
    std::string_view label(name);
    std::string air;
    if (const auto prefix = airPrefix(label); !prefix.empty()) {
        const auto report = label.substr(prefix.size());
        if (!report.starts_with("dispatch_")) {
            static constexpr Summary observations[] = {
#include "../data/air-reports-zh-hans.inc"
            };
            for (const auto& [key, caption, english] : observations) {
                if (report.starts_with(key)) return radio_ui::pick(caption,english);
            }
            return nullptr;
        }
        air = "air_";
        air.append(report.substr(std::string_view("dispatch_").size()));
        label = air;
    }
    // 这些名称只验证了语音类别。方括号用于标明事件提示，避免把它当逐字译文。
    static constexpr Summary captions[] = {
#include "../data/officer-captions-zh-hans.inc"
    };
    for (const auto& [prefix, text, english] : captions) {
        if (label.starts_with(prefix)) {
            return radio_ui::pick(text,english);
        }
    }
    return nullptr;
}

DispatchText formatPoliceCaption(PoliceSpeaker speaker, DispatchText text) {
    const std::string_view prefix = speaker == PoliceSpeaker::Air ? radio_ui::pick("空警 | ","Air | ") :
        speaker == PoliceSpeaker::Officer ? radio_ui::pick("警员 | ","Officer | ") : radio_ui::pick("调度 | ","Dispatch | ");
    text.text.insert(0, prefix);
    for (auto& range : text.variables) {
        if (range.length) {
            range.offset += static_cast<std::uint32_t>(prefix.size());
        }
    }
    return text;
}

void PoliceSubtitles::poll(std::uintptr_t gameBase, ULONGLONG now, ULONGLONG resumeAfter, bool wanted,
                           bool showAmbient, int ambientOpacity) {
    ambientAlpha_ = std::clamp(ambientOpacity, 0, 100) / 100.f;
    if (!showAmbient) {
        ambient_ = {};
        ambientFadeAt_ = 0;
    }
    if (wanted) {
        if (now >= pursuitUntil_) {
            pursuitStartedAt_ = now > WANTED_POLL_TOLERANCE_MS ? now - WANTED_POLL_TOLERANCE_MS : 0;
        }
        pursuitUntil_ = now + AFTER_WANTED_MS;
    }
    const bool showOfficers = now < pursuitUntil_;
    // 调度由实际播报事件确认，通缉结束时只清除待显示的警员提示。
    if (!showOfficers) {
        std::erase_if(pending_, [now](const Caption& caption) {
            if (caption.speaker == PoliceSpeaker::Dispatch) return false;
            logCaptionEvent(caption.speaker, caption.sequence, caption.startedAt, now, "pursuit-ended");
            return true;
        });
    }

    if (!readEvents_ && !readDispatchEvents_ && !reportWanted_) {
        const auto module = findEventModule(gameBase);
        if (!module) {
            return;
        }
        readEvents_ = reinterpret_cast<ReadPoliceEvents>(GetProcAddress(module, POLICE_EVENT_EXPORT));
        readDispatchEvents_ = reinterpret_cast<ReadPoliceDispatchEvents>(
            GetProcAddress(module, POLICE_DISPATCH_EVENT_EXPORT));
        reportWanted_ = reinterpret_cast<ReportPoliceWanted>(GetProcAddress(module, POLICE_WANTED_EXPORT));
    }

    if (reportWanted_ && police_runtime::diagnostics()) {
        reportWanted_(now, wanted ? TRUE : FALSE);
    }

    // 继续消费未显示的事件，记录过滤原因，并防止开始通缉时补播背景消息。
    const auto filterReason = [=, this](PoliceSpeaker speaker, ULONGLONG start) -> const char* {
        if (start < resumeAfter) {
            return "before-overlay-resume";
        }
        if (speaker != PoliceSpeaker::Dispatch && !showOfficers) {
            return "outside-pursuit";
        }
        if (speaker != PoliceSpeaker::Dispatch && start < pursuitStartedAt_) {
            return "before-pursuit";
        }
        return start <= now && now - start > MAX_EVENT_DELAY_MS ? "event-too-old" : nullptr;
    };
    if (readEvents_) {
        std::array<PoliceRadioEvent, 32> events{};
        const auto count = readEvents_(lastSequence_, events.data(), static_cast<unsigned>(events.size()));
        for (unsigned index = 0; index < std::min<std::size_t>(count, events.size()); ++index) {
            const auto& event = events[index];
            // 只认发话方前缀，避免把调度呼叫空中支援或水上追捕误标成专属警组。
            const auto speaker = event.name && !airPrefix(event.name).empty() ?
                PoliceSpeaker::Air : PoliceSpeaker::Officer;
            advanceSequence(speaker, lastSequence_, event.sequence, now);
            const char* reason = filterReason(speaker, event.startedAt);
            const char* text = reason ? nullptr : policeReplyFor(event);
            if (!reason && !text) text = policeCaptionFor(event.name);
            if (reason || !text) {
                logCaptionEvent(speaker, event.sequence, event.startedAt, now, reason ? reason : "no-caption-map");
                continue;
            }
            queueCaption(speaker, {std::string(text), {}}, event.sequence, event.startedAt, event.durationMs, now);
        }
    }

    if (readDispatchEvents_) {
        std::array<PoliceDispatchEvent, 8> events{};
        const auto count = readDispatchEvents_(lastDispatchSequence_, events.data(), static_cast<unsigned>(events.size()));
        for (unsigned index = 0; index < std::min<std::size_t>(count, events.size()); ++index) {
            const auto& event = events[index];
            constexpr auto speaker = PoliceSpeaker::Dispatch;
            advanceSequence(speaker, lastDispatchSequence_, event.sequence, now);
            const char* reason = filterReason(speaker, event.startedAt);
            if (!event.text.front()) {
                logCaptionEvent(speaker, event.sequence, event.startedAt, now, "empty-dispatch-text");
                continue;
            }
            const auto end = std::find(event.text.begin(), event.text.end(), '\0');
            const std::string_view text(event.text.data(), static_cast<std::size_t>(end - event.text.begin()));
            auto localized = radio_ui::english ? DispatchText{std::string(text),{}} : localizeDispatchText(text);
            // 只记录真实的播报事件，切入菜单时被丢弃的字幕也可用于后续补译。
            if (!radio_ui::english && police_runtime::diagnostics()) recordMissingDispatch(text, localized);
            if (reason) {
                logCaptionEvent(speaker, event.sequence, event.startedAt, now, reason);
                continue;
            }
            // 背景调度只覆盖独立行，不进入玩家队列，也不受警星变化影响。
            if (!event.playerDispatch) {
                logCaptionEvent(speaker, event.sequence, event.startedAt, now,
                                showAmbient ? "ambient-active" : "ambient-hidden");
                if (showAmbient) {
                    ambient_ = {formatPoliceCaption(speaker, std::move(localized)), event.startedAt,
                                event.durationMs, speaker, event.sequence};
                    ambientFadeAt_ = now + std::clamp<ULONGLONG>(event.durationMs, 2500, 5000);
                }
                continue;
            }
            queueCaption(speaker, std::move(localized), event.sequence, event.startedAt, event.durationMs, now);
        }
    }
    showNextCaption(now);
}

void PoliceSubtitles::queueCaption(PoliceSpeaker speaker, DispatchText text, std::uint64_t sequence,
                                  ULONGLONG startedAt, std::uint32_t durationMs, ULONGLONG now) {
    const auto position = std::upper_bound(pending_.begin(), pending_.end(), startedAt,
        [](ULONGLONG start, const Caption& caption) { return start < caption.startedAt; });
    pending_.insert(position,
        Caption{formatPoliceCaption(speaker, std::move(text)), startedAt, durationMs, speaker, sequence});
    if (pending_.size() > MAX_PENDING_CAPTIONS) {
        const auto& dropped = pending_.front();
        logCaptionEvent(dropped.speaker, dropped.sequence, dropped.startedAt, now, "queue-full");
        pending_.pop_front();
    }
}

void PoliceSubtitles::showNextCaption(ULONGLONG now) {
    while (!pending_.empty() && pending_.front().startedAt <= now &&
        now - pending_.front().startedAt > MAX_QUEUE_WAIT_MS) {
        const auto& dropped = pending_.front();
        logCaptionEvent(dropped.speaker, dropped.sequence, dropped.startedAt, now, "queue-expired");
        pending_.pop_front();
    }
    if (pending_.empty() || now < nextCaptionAt_) {
        return;
    }

    const auto& next = pending_.front();
    // 调度语音任务进入开始状态后，实际出声可能还要等一小段时间。
    const auto delay = next.speaker == PoliceSpeaker::Dispatch ? DISPATCH_DISPLAY_DELAY_MS : 0;
    if (now < next.startedAt + delay) {
        return;
    }

    if (now >= historyFadeAt_ + FADE_MS) {
        captions_ = {};
    }
    auto caption = std::move(pending_.front());
    pending_.pop_front();
    const auto duration = std::clamp<ULONGLONG>(caption.durationMs, 450, 11500);
    historyFadeAt_ = std::max(historyFadeAt_, now + duration + QUIET_AFTER_PLAYBACK_MS);
    nextCaptionAt_ = now + MIN_CAPTION_INTERVAL_MS;
    std::move_backward(captions_.begin(), captions_.end() - 1, captions_.end());
    logCaptionEvent(caption.speaker, caption.sequence, caption.startedAt, now, "caption-active");
    captions_.front() = std::move(caption);
}

void PoliceSubtitles::discardPending(const char* reason) {
    if (pending_.empty()) {
        return;
    }
    const auto now = GetTickCount64();
    for (const auto& caption : pending_) {
        logCaptionEvent(caption.speaker, caption.sequence, caption.startedAt, now, reason);
    }
    pending_.clear();
}

void PoliceSubtitles::clear() {
    discardPending();
    captions_ = {};
    ambient_ = {};
    ambientFadeAt_ = 0;
    historyFadeAt_ = 0;
    nextCaptionAt_ = 0;
}

PoliceDisplay PoliceSubtitles::display(ULONGLONG now) const {
    PoliceDisplay result{};
    std::size_t visible = 0;
    if (ambientFadeAt_ && now < ambientFadeAt_ + AMBIENT_FADE_MS) {
        const float fade = now <= ambientFadeAt_ ? 1.f :
            1.f - static_cast<float>(now - ambientFadeAt_) / AMBIENT_FADE_MS;
        result[visible++] = {ambient_.content.text.c_str(), fade,
                             {}, PoliceSpeaker::Dispatch, true, ambientAlpha_};
    }
    if (now >= historyFadeAt_ + FADE_MS) return result;

    const float opacity = now < historyFadeAt_ ? 1.0f :
        1.0f - static_cast<float>(now - historyFadeAt_) / static_cast<float>(FADE_MS);
    for (std::size_t index = captions_.size(); index > 0; --index) {
        const auto& caption = captions_[index - 1];
        if (!caption.content.text.empty()) {
            result[visible++] = {caption.content.text.c_str(),
                opacity * (1.0f - static_cast<float>(index - 1) * 0.16f), caption.content.variables, caption.speaker};
        }
    }
    return result;
}

}
