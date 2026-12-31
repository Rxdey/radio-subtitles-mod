#include "local-audio.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propkey.h>
#include <propsys.h>
#include <shobjidl.h>
#include <xaudio2.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#pragma warning(push, 0)
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"
#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"
#pragma warning(pop)

namespace radio_subtitles::local {
namespace {

using Microsoft::WRL::ComPtr;

template<class Error = std::runtime_error>
void require(HRESULT status, const char* what) {
    if (FAILED(status)) {
        char info[160]{};
        std::snprintf(info, sizeof(info), "%s (0x%08lX)", what, status);
        throw Error(info);
    }
}

struct Variant : PROPVARIANT {
    Variant() { PropVariantInit(this); }
    ~Variant() { PropVariantClear(this); }
};

std::wstring getTag(IPropertyStore* store, REFPROPERTYKEY key) {
    Variant value;
    if (FAILED(store->GetValue(key, &value))) return {};
    if (value.vt == VT_LPWSTR && value.pwszVal) return value.pwszVal;
    std::wstring result;
    if (value.vt == (VT_VECTOR | VT_LPWSTR)) {
        for (ULONG i = 0; i < value.calpwstr.cElems; ++i) {
            if (!result.empty()) result += L" / ";
            result += value.calpwstr.pElems[i];
        }
    }
    return result;
}

bool isOgg(const fs::path& path) {
    return !_wcsicmp(path.extension().c_str(), L".ogg");
}

bool isFlac(const fs::path& path) {
    return !_wcsicmp(path.extension().c_str(), L".flac");
}

bool isMp3(const fs::path& path) {
    return !_wcsicmp(path.extension().c_str(), L".mp3");
}

struct Mp3Stream {
    drmp3 decoder{};
    std::vector<drmp3_seek_point> points;

    explicit Mp3Stream(const fs::path& path) {
        if (!drmp3_init_file_w(&decoder, path.c_str(), nullptr))
            throw std::runtime_error("Cannot open MP3 stream");
    }
    Mp3Stream(const Mp3Stream&) = delete;
    Mp3Stream& operator=(const Mp3Stream&) = delete;
    ~Mp3Stream() { drmp3_uninit(&decoder); }

    void seek(int offsetMs) {
        if (!offsetMs) return;
        // 仅续播时建立定位表。解码器借用表内存，直到同一工作线程销毁它。
        drmp3_uint32 count = 128;
        points.resize(count);
        if (!drmp3_calculate_seek_points(&decoder, &count, points.data()) ||
            !drmp3_bind_seek_table(&decoder, count, points.data()))
            throw std::runtime_error("Cannot index MP3 stream");
        if (!drmp3_seek_to_pcm_frame(&decoder, UINT64(offsetMs) * decoder.sampleRate / 1000))
            throw std::runtime_error("MP3 seek failed at " + std::to_string(offsetMs) + " ms");
    }
};

using Flac = std::unique_ptr<drflac, decltype(&drflac_close)>;

Flac openFlac(const fs::path& path) {
    Flac stream(drflac_open_file_w(path.c_str(), nullptr), drflac_close);
    if (!stream) throw std::runtime_error("Cannot open FLAC stream");
    if (!stream->sampleRate || stream->sampleRate > 384000 || !stream->channels || stream->channels > 2)
        throw std::runtime_error("Unsupported FLAC sample rate or channel count");
    return stream;
}

using Vorbis = std::unique_ptr<stb_vorbis, decltype(&stb_vorbis_close)>;

Vorbis openVorbis(const fs::path& path) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") || !file) throw std::runtime_error("Cannot open OGG");
    int error = 0;
    Vorbis stream(stb_vorbis_open_file(file, 1, &error, nullptr), stb_vorbis_close);
    if (!stream) throw std::runtime_error("Invalid Vorbis stream " + std::to_string(error));
    return stream;
}

ComPtr<IMFSourceReader> openReader(const fs::path& path) {
    ComPtr<IMFSourceReader> reader;
    require(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader), "Cannot open audio file");
    require(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE), "Cannot select streams");
    require(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE), "No audio track");
    return reader;
}

}

MediaRuntime::MediaRuntime() {
    require(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM initialization");
    const auto status = MFStartup(MF_VERSION);
    if (FAILED(status)) {
        CoUninitialize();
        require(status, "Media Foundation startup");
    }
}

MediaRuntime::~MediaRuntime() {
    if (FAILED(MFShutdown())) logError("Media Foundation shutdown failed");
    CoUninitialize();
}

int audioDuration(const fs::path& file) {
    double duration = 0;
    if (isMp3(file)) {
        Mp3Stream stream(file);
        const auto frames = drmp3_get_pcm_frame_count(&stream.decoder);
        duration = 1000.0 * frames / stream.decoder.sampleRate;
    } else if (isFlac(file)) {
        auto stream = openFlac(file);
        // STREAMINFO 可省略总帧数，仅此时在扫描线程顺序统计。
        auto frames = stream->totalPCMFrameCount;
        if (!frames) frames = drflac_read_pcm_frames_s16(stream.get(), UINT64_MAX, nullptr);
        duration = 1000.0 * frames / stream->sampleRate;
    } else if (isOgg(file)) {
        auto ogg = openVorbis(file);
        duration = 1000.0 * stb_vorbis_stream_length_in_seconds(ogg.get());
    } else {
        auto reader = openReader(file);
        ComPtr<IMFMediaType> type;
        require(reader->GetNativeMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, &type), "Missing audio stream");
        Variant value;
        require(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value),
            "Missing duration");
        if (value.vt == VT_UI8) duration = static_cast<double>(value.uhVal.QuadPart) / 10000.0;
    }
    if (!(duration >= 1 && duration < INT_MAX)) throw std::runtime_error("Unsupported duration");
    return static_cast<int>(duration);
}

void readTags(Song& song) {
    if (isOgg(song.file)) {
        auto ogg = openVorbis(song.file);
        const auto comments = stb_vorbis_get_comment(ogg.get());
        for (int index = 0; index < comments.comment_list_length; ++index) {
            const char* tag = comments.comment_list[index];
            if (!_strnicmp(tag, "TITLE=", 6)) song.title = wide(tag + 6);
            if (!_strnicmp(tag, "ARTIST=", 7)) song.artist = wide(tag + 7);
        }
        return;
    }
    ComPtr<IPropertyStore> store;
    require(SHGetPropertyStoreFromParsingName(song.file.c_str(), nullptr, GPS_BESTEFFORT, IID_PPV_ARGS(&store)),
        "Metadata unavailable");
    song.title = getTag(store.Get(), PKEY_Title);
    song.artist = getTag(store.Get(), PKEY_Music_Artist);
}

// 同一播放线程复用输出设备。暂停和换歌仅销毁歌曲声部，避免反复初始化设备。
class AudioOutput {
public:
    ComPtr<IXAudio2> engine;
    IXAudio2MasteringVoice* master = nullptr;

    ~AudioOutput() {
        if (master) master->DestroyVoice();
    }
};

std::shared_ptr<AudioOutput> openOutput() {
    auto output = std::make_shared<AudioOutput>();
    require<OutputError>(XAudio2Create(&output->engine), "Create audio engine");
    require<OutputError>(output->engine->CreateMasteringVoice(&output->master), "Open output device");
    return output;
}

IXAudio2SourceVoice* openPcmVoice(const std::shared_ptr<AudioOutput>& output,const WAVEFORMATEX& format) {
    IXAudio2SourceVoice* voice{};
    require<OutputError>(output->engine->CreateSourceVoice(&voice,&format),"Create broadcast output");
    return voice;
}

enum class Packet { Data, Seeking, Empty, End };

struct SongDecoder {
    ComPtr<IMFSourceReader> reader;
    Vorbis ogg{nullptr, stb_vorbis_close};
    Flac flac{nullptr, drflac_close};
    std::unique_ptr<Mp3Stream> mp3;
    WAVEFORMATEX format{};
    int origin = 0;
    bool ended = false;
    bool seeking = false;
    LONGLONG lastSkipped = LLONG_MIN;

    void setPcmFormat(unsigned rate, WORD channels) {
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = channels;
        format.nSamplesPerSec = rate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = static_cast<WORD>(channels * sizeof(short));
        format.nAvgBytesPerSec = rate * format.nBlockAlign;
    }

    void prepare(const Song& song, int offset) {
        origin = offset;
        if (isMp3(song.file)) {
            mp3 = std::make_unique<Mp3Stream>(song.file);
            mp3->seek(offset);
            setPcmFormat(mp3->decoder.sampleRate, static_cast<WORD>(mp3->decoder.channels));
        } else if (isFlac(song.file)) {
            flac = openFlac(song.file);
            const auto frame = UINT64(offset) * flac->sampleRate / 1000;
            if (offset && !drflac_seek_to_pcm_frame(flac.get(), frame))
                throw std::runtime_error("FLAC seek failed at " + std::to_string(offset) + " ms");
            setPcmFormat(flac->sampleRate, flac->channels);
        } else if (isOgg(song.file)) {
            ogg = openVorbis(song.file);
            const auto info = stb_vorbis_get_info(ogg.get());
            setPcmFormat(info.sample_rate, 2);
            if (offset && !stb_vorbis_seek(ogg.get(), static_cast<unsigned>(UINT64(offset) * info.sample_rate / 1000))) {
                throw std::runtime_error("Vorbis seek failed");
            }
        } else {
            reader = openReader(song.file);
            ComPtr<IMFMediaType> type;
            require(MFCreateMediaType(&type), "Create PCM media type");
            require(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio), "Set audio type");
            require(type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM), "Set PCM codec");
            require(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16), "Set PCM depth");
            require(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, type.Get()), "Decode PCM");
            ComPtr<IMFMediaType> pcm;
            require(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &pcm), "Get PCM format");
            WAVEFORMATEX* raw = nullptr;
            UINT32 length = 0;
            require(MFCreateWaveFormatExFromMFMediaType(pcm.Get(), &raw, &length), "Read sample format");
            format = *raw;
            CoTaskMemFree(raw);
            if (format.nChannels < 1 || format.nChannels > 2 || format.wBitsPerSample != 16 ||
                format.nBlockAlign != format.nChannels * 2) throw std::runtime_error("Unsupported PCM format");
            format.wFormatTag = WAVE_FORMAT_PCM;
            format.cbSize = 0;
            if (offset) {
                Variant position;
                position.vt = VT_I8;
                position.hVal.QuadPart = static_cast<LONGLONG>(offset) * 10000;
                require(reader->SetCurrentPosition(GUID_NULL, position), "Seek audio");
                seeking = true;
            }
        }
        if (!format.nSamplesPerSec || format.nSamplesPerSec > 384000) throw std::runtime_error("Invalid sample rate");
    }

    Packet decode(std::vector<BYTE>& block) {
        block.clear();
        if (flac || ogg || mp3) {
            // 统一输出交错的 16 位 PCM，保留 FLAC 和 MP3 的原始声道数和采样率。
            constexpr unsigned PACKET_FRAMES = 4096;
            block.resize(PACKET_FRAMES * format.nBlockAlign);
            auto* pcm = reinterpret_cast<short*>(block.data());
            UINT64 frames = 0;
            if (flac) frames = drflac_read_pcm_frames_s16(flac.get(), PACKET_FRAMES, pcm);
            else if (mp3) frames = drmp3_read_pcm_frames_s16(&mp3->decoder, PACKET_FRAMES, pcm);
            else frames = stb_vorbis_get_samples_short_interleaved(ogg.get(), 2, pcm, PACKET_FRAMES * 2);
            if (!frames && flac && flac->currentPCMFrame < flac->totalPCMFrameCount)
                throw std::runtime_error("Unexpected end of FLAC stream");
            block.resize(frames * format.nBlockAlign);
            ended = !frames;
            return ended ? Packet::End : Packet::Data;
        }
        DWORD flags = 0;
        LONGLONG stamp = 0;
        ComPtr<IMFSample> sample;
        require(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, &stamp, &sample),
            "Audio packet decode");
        if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) {
            throw std::runtime_error("Audio format changed or decoder failed");
        }
        ended = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
        if (!sample) return ended ? Packet::End : Packet::Empty;
        ComPtr<IMFMediaBuffer> buffer;
        require(sample->ConvertToContiguousBuffer(&buffer), "Get PCM buffer");
        DWORD length = 0;
        require(buffer->GetCurrentLength(&length), "Read PCM length");
        if (!length) return ended ? Packet::End : Packet::Empty;
        // 系统解码器可能从目标之前开始输出，仅时间戳前进的有效包算定位进展。
        std::size_t skip = 0;
        if (seeking) {
            const auto delta = static_cast<LONGLONG>(origin) * 10000 - stamp;
            if (delta > 0) skip = static_cast<UINT64>(delta) * format.nSamplesPerSec / 10000000 * format.nBlockAlign;
            if (skip >= length) {
                if (ended) return Packet::End;
                if (stamp <= lastSkipped) return Packet::Empty;
                lastSkipped = stamp;
                return Packet::Seeking;
            }
#ifndef RADIO_PUBLIC_BUILD
            logError("Seek targetMs=" + std::to_string(origin) + " firstPcmMs=" +
                std::to_string((stamp + static_cast<LONGLONG>(skip / format.nBlockAlign) *
                    10000000 / format.nSamplesPerSec) / 10000));
#endif
            seeking = false;
        }
        block.resize(length - skip);
        BYTE* data = nullptr;
        require(buffer->Lock(&data, nullptr, nullptr), "Lock PCM data");
        if (!block.empty()) std::memcpy(block.data(), data + skip, block.size());
        require(buffer->Unlock(), "Release PCM data");
        return Packet::Data;
    }
};

struct PcmReader::Impl : SongDecoder {};

PcmReader::PcmReader(const Song& song, int offsetMs) : impl_(std::make_unique<Impl>()) {
    impl_->prepare(song, offsetMs);
}

PcmReader::~PcmReader() = default;
unsigned PcmReader::rate() const { return impl_->format.nSamplesPerSec; }
unsigned PcmReader::channels() const { return impl_->format.nChannels; }

bool PcmReader::next(std::vector<BYTE>& buffer, bool (*cancelSeek)()) {
    constexpr unsigned MAX_STALLED_PACKETS = 256;
    unsigned stalled = 0, skipped = 0;
    while (!impl_->ended) {
        switch (impl_->decode(buffer)) {
        case Packet::Data: return true;
        case Packet::End: return false;
        case Packet::Seeking:
            stalled = 0;
            if (cancelSeek && ++skipped % 32 == 0 && cancelSeek()) throw SeekCancelled{};
            break;
        case Packet::Empty:
            if (++stalled >= MAX_STALLED_PACKETS)
                throw std::runtime_error("Decoder stalled at targetMs=" + std::to_string(impl_->origin) +
                    " after 256 empty or non-advancing samples");
            break;
        }
    }
    return false;
}

}
