#include "wave-fixture.h"
#include "local-audio.h"
#include "local-stream.h"
#include "radio-bridge.h"
#include <iostream>
#include <fstream>
#include <cmath>
#include <stdexcept>

using namespace radio_subtitles::local;

extern "C" {
void (*__imp_logLine)(const char*) = +[](const char* line) { std::cerr << line << '\n'; };
}

namespace radio_subtitles::local {
// 模拟驻留混音端，测试仍使用真实的 WAV 解码器和混音队列。
FeedOwner testOwner;
unsigned bindings{}, detachments{};
void bindNativeStream(MixerStream* stream) {
    ++bindings;
    testOwner.change(0, stream, AudioFeed::pullLocal);
}
void unbindNativeStream(MixerStream* stream) {
    ++detachments;
    testOwner.change(0, stream, nullptr);
}
}

namespace {
void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

void checkBoost() {
    for (int percent : {0,50,100,105,150,200}) {
        RadioGain gain(percent);
        float previous=0;
        for (int i=0;i<=32768;++i) {
            float left=i/32768.f,right=-left*.5f;
            gain.apply(left,right);
            check(left>=previous-1e-6f && left<=1.000001f && right==-left*.5f,"Peak or balance");
            if (i<=8192 || percent<=100) check(left==i/32768.f*(percent/100.f),"Linear gain");
            previous=left;
        }
    }
    short samples[]={4096,-2048,32767,-32768};
    std::vector<BYTE> pcm(sizeof(samples));
    std::memcpy(pcm.data(),samples,sizeof(samples));
    RadioGain(200).boostPcm(pcm,2);
    std::memcpy(samples,pcm.data(),sizeof(samples));
    check(samples[0]==8192 && samples[1]==-4096 && samples[2]>32760 && samples[3]==-32768,"PCM gain");
    Song song;
    song.file=makeWave(48000,2);
    MixerStream stream(song,0);
    stream.update(200);
    MixerBlock block;
    check(stream.pull(1,block) && std::abs(block.left[20])>.4f,"200% mixer gain");
}

void checkReload() {
    Song song;
    song.file = makeWave(48000, 2);
    MixerStream first(song, 0), second(song, 0);
    first.update(80);
    second.update(80);
    FeedOwner owner;
    MixerBlock block{};
    owner.change(0, &first, AudioFeed::pullLocal);
    check(owner.source.pull(1, block), "Initial audio missing");
    const auto session = owner.takeOver();
    check(!owner.source.pull(2, block), "Reload retained old source");
    owner.change(session, &second, AudioFeed::pullLocal);
    owner.change(0, &first, nullptr);
    owner.change(0, &first, AudioFeed::pullLocal);
    check(owner.source.pull(3, block) && std::abs(block.left[20]) > .1f &&
          first.update(80) == 5 && second.update(80) == 5, "Stale worker replaced new stream");
    const auto next = owner.takeOver();
    owner.change(next, &first, AudioFeed::pullLocal);
    owner.change(session, &second, nullptr);
    check(owner.source.pull(4, block) && first.update(80) == 10, "Second reload failed");
    owner.change(next, &first, nullptr);
    check(!owner.source.pull(5, block), "Unbound source still active");
}

void checkPause() {
    Song song;
    song.file = makeWave(44100, 2);
    LocalStream local;
    MixerStream reference(song, 0);
    MixerBlock actual{}, expected{};
    int offset = 0;
    unsigned frames = 0;
    for (unsigned i = 0; i < 188; ++i) {
        // 在半曲和最后一块之前暂停，恢复首帧刻意复用暂停前的混音编号。
        const bool resume = i == 90 || i == 187;
        if (resume) {
            local.pause(offset);
            local.pause(offset);
            check(local.open() && !testOwner.source.pull(i, actual), "Pause retained an active feed");
            check(offset == static_cast<int>(frames / 48), "Pause checkpoint included buffered frames");
        }
        // 首次启动后不给路径，若误重开文件会直接失败。
        check(local.play(i ? Song{} : song, offset, 100) == static_cast<int>(frames / 48), "Resume position");
        check(reference.update(100) >= 0 && reference.pull(i, expected), "Reference underrun");
        const unsigned tick = resume ? i - 1 : i;
        check(testOwner.source.pull(tick, actual) && actual.valid == expected.valid &&
              actual.left == expected.left && actual.right == expected.right, "Pause lost or replayed PCM");
        frames += actual.valid;
        check(testOwner.source.pull(tick, actual) && actual.left == expected.left, "Duplicate output advanced");
    }
    check(frames == MIX_RATE && local.play(song, offset, 100) < 0, "Premature or delayed song end");
    local.close(offset);
    check(!local.open() && offset == 1000 && bindings == 3 && detachments == 3, "Unbalanced pause/resume");
    {
        LocalStream worker;
        worker.play(song, 0, 100);
    }
    check(!testOwner.source.pull(1, actual) && detachments == 4, "Worker exit left a dangling feed");
    local.play(song, 0, 100);
    check(testOwner.source.pull(1, actual), "Restart after close");
    local.pause(offset);
    local.close(offset);
    check(!local.open() && offset == 5 && detachments == 5, "Close while paused lost progress");
}

// 顺序解码作参照，逐字节验证每次定位后返回的首包，不只检查进度数值。
void checkSeekSamples(const Song& song) {
    PcmReader reference(song, 0);
    const auto stride = reference.channels() * sizeof(short);
    std::vector<BYTE> packet, actual, expected;
    std::size_t start = 0;
    for (int target : {26749, 26750, 30000, 60000, 120000, 180000, song.durationMs - 100, song.durationMs - 1}) {
        const auto offset = UINT64(target) * reference.rate() / 1000 * stride;
        PcmReader seek(song, target);
        check(seek.next(actual), "Seek returned no PCM");
        while (start + expected.size() < offset + actual.size()) {
            if (start + expected.size() <= offset) {
                start += expected.size();
                expected.clear();
            }
            check(reference.next(packet), "Unexpected reference EOF");
            expected.insert(expected.end(), packet.begin(), packet.end());
        }
        check(!std::memcmp(expected.data() + (offset - start), actual.data(), actual.size()), "Seek PCM mismatch");
    }
    start += expected.size();
    while (reference.next(packet)) start += packet.size();
    check(start / stride * 1000 / reference.rate() == UINT64(song.durationMs), "Duration mismatch");
}

// 可选传入超过三分钟的曲目，覆盖原第 256 包附近及长距离定位。
void checkSeek(const fs::path& file) {
    Song song;
    song.file = file;
    const int duration = audioDuration(file);
    song.durationMs = duration;
    check(duration > 180200, "Seek fixture too short");
    if (!_wcsicmp(file.extension().c_str(), L".flac") || !_wcsicmp(file.extension().c_str(), L".mp3"))
        checkSeekSamples(song);
    LocalStream stream;
    MixerBlock block{};
    for (int target : {26749, 26750, 30000, 60000, 120000, 180000, duration - 100}) {
        int position = stream.play(song, target, 100);
        check(position == target && testOwner.source.pull(1, block) && block.valid == MIX_FRAMES,
              "Missing PCM after reopening");
        stream.close(position);
        check(position == target + 5, "Seek checkpoint drift");
    }
    try {
        stream.play(song, 180000, 100, [] { return true; });
        // 支持直接定位的解码器可能无需检查取消请求。
        int position = 0;
        stream.close(position);
    } catch (const SeekCancelled&) {
        std::cout << "Cancelled pending seek.\n";
        check(!stream.open() && !testOwner.source.pull(2, block), "Cancelled seek retained mixer");
        check(stream.play(song, 30000, 100) == 30000 && testOwner.source.pull(3, block), "Retry after cancel");
    }
}

void checkStream(unsigned rate, unsigned channels) {
    Song song;
    song.file = makeWave(rate, channels);
    MixerStream stream(song, 0);
    MixerBlock block, duplicate;
    check(!stream.pull(0, block) && block.left[10] == 0, "Empty stream must return silence");
    check(stream.update(50) == 0, "Buffered data must not advance lyrics");
    unsigned frames = 0;
    for (unsigned tick = 1; tick < 300; ++tick) {
        check(stream.pull(tick, block), "Unexpected underrun");
        check(stream.pull(tick, duplicate) && block.left == duplicate.left &&
              block.right == duplicate.right && duplicate.valid == block.valid, "Repeated tick");
        for (unsigned i = 0; i < block.valid; ++i) {
            check(std::abs(block.left[i]) < .25f, "Gain limit");
            check(block.left[i] == (channels == 1 ? block.right[i] : -block.right[i]), "Channels crossed");
        }
        if (tick == 1) check(std::abs(block.left[20]) > .1f, "No signal");
        frames += block.valid;
        check(stream.positionMs() == static_cast<int>(frames / 48), "checkpoint before producer update");
        const auto position = stream.update(50);
        if (position < 0) break;
        check(position == static_cast<int>(frames / 48), "Clock advanced more than once");
    }
    check(frames == MIX_RATE && block.valid == 128 && block.left[128] == 0, "Tail padding or resample drift");
    check(!stream.pull(400, block) && !block.valid, "Stale audio after end");
}

}

int wmain(int argc, wchar_t** argv) {
    try {
        MediaRuntime runtime;
        checkBoost();
        checkReload();
        checkPause();
        for (int i = 1; i < argc; ++i) checkSeek(argv[i]);
        for (unsigned input : {32000u, 44100u, 48000u, 96000u}) {
            checkStream(input, 1);
            checkStream(input, 2);
        }
        std::cout << "Checked 48kHz mixer, stereo, mono, clock, gain, silence and tail padding.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
