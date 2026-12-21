#include "local-audio.h"
#include "radio-gain.h"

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
#include <fstream>
#include <stdexcept>

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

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
    if (isOgg(file)) {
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
    // Media Foundation 在部分系统上把 FLAC 时长截断到整秒，优先使用 STREAMINFO 采样数。
    if (!_wcsicmp(file.extension().c_str(), L".flac")) {
        std::array<BYTE, 26> header{};
        std::ifstream input(file, std::ios::binary);
        if (input.read(reinterpret_cast<char*>(header.data()), header.size()) &&
            std::memcmp(header.data(), "fLaC", 4) == 0 && (header[4] & 127) == 0) {
            UINT64 packed = 0;
            for (int i = 18; i < 26; ++i) packed = (packed << 8) | header[i];
            const auto samples = packed & 0xFFFFFFFFFULL;
            const auto rate = packed >> 44;
            if (samples && rate) duration = static_cast<double>(samples * 1000 / rate);
        }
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

struct SongDecoder {
    ComPtr<IMFSourceReader> reader;
    Vorbis ogg{nullptr, stb_vorbis_close};
    WAVEFORMATEX format{};
    int origin = 0;
    bool ended = false;
    bool seeking = false;
    void prepare(const Song& song, int offset) {
        origin = offset;
        if (isOgg(song.file)) {
            ogg = openVorbis(song.file);
            const auto info = stb_vorbis_get_info(ogg.get());
            format.wFormatTag = WAVE_FORMAT_PCM;
            format.nChannels = 2;
            format.nSamplesPerSec = info.sample_rate;
            format.wBitsPerSample = 16;
            format.nBlockAlign = 4;
            format.nAvgBytesPerSec = info.sample_rate * 4;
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

    void decode(std::vector<BYTE>& block) {
        block.clear();
        if (ogg) {
            block.resize(16384);
            const int frames = stb_vorbis_get_samples_short_interleaved(ogg.get(), 2,
                reinterpret_cast<short*>(block.data()), static_cast<int>(block.size() / 2));
            block.resize(static_cast<std::size_t>(frames) * 4);
            ended = !frames;
            return;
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
        if (!sample) return;
        ComPtr<IMFMediaBuffer> buffer;
        require(sample->ConvertToContiguousBuffer(&buffer), "Get PCM buffer");
        DWORD length = 0;
        require(buffer->GetCurrentLength(&length), "Read PCM length");
        // MP4 定位可能从前一个采样块开始，裁掉目标时间之前的音频。
        std::size_t skip = 0;
        if (seeking) {
            const auto delta = static_cast<LONGLONG>(origin) * 10000 - stamp;
            if (delta > 0) skip = static_cast<UINT64>(delta) * format.nSamplesPerSec / 10000000 * format.nBlockAlign;
            if (skip >= length) return;
            seeking = false;
        }
        block.resize(length - skip);
        BYTE* data = nullptr;
        require(buffer->Lock(&data, nullptr, nullptr), "Lock PCM data");
        if (!block.empty()) std::memcpy(block.data(), data + skip, block.size());
        require(buffer->Unlock(), "Release PCM data");
    }
};

struct PcmReader::Impl : SongDecoder {};

PcmReader::PcmReader(const Song& song, int offsetMs) : impl_(std::make_unique<Impl>()) {
    impl_->prepare(song, offsetMs);
}

PcmReader::~PcmReader() = default;
unsigned PcmReader::rate() const { return impl_->format.nSamplesPerSec; }
unsigned PcmReader::channels() const { return impl_->format.nChannels; }

bool PcmReader::next(std::vector<BYTE>& buffer) {
    for (int tries = 0; !impl_->ended && tries < 256; ++tries) {
        impl_->decode(buffer);
        if (!buffer.empty()) return true;
    }
    if (!impl_->ended) throw std::runtime_error("Decoder returned too many empty samples");
    return false;
}

struct AudioStream::Impl : SongDecoder {
    std::shared_ptr<AudioOutput> output;
    IXAudio2SourceVoice* source = nullptr;
    std::array<std::vector<BYTE>, 8> blocks;
    std::size_t next = 0;
    bool started = false;
    ULONGLONG lastActivity = 0;
    UINT64 previousSamples = 0;

    ~Impl() {
        if (source) source->DestroyVoice();
    }

    void prepareOutput() {
        if (!output) output = openOutput();
        const auto hr = output->engine->CreateSourceVoice(&source, &format);
        // 无效歌曲格式仍按坏文件跳过，丢失输出设备则等待同一首歌重试。
        if (hr == XAUDIO2_E_INVALID_CALL || hr == E_INVALIDARG) require(hr, "Unsupported music format");
        require<OutputError>(hr, "Create music voice");
        lastActivity = GetTickCount64();
    }

};

AudioStream::AudioStream(const Song& song, int offsetMs, int volume, std::shared_ptr<AudioOutput> output)
    : impl_(std::make_unique<Impl>()) {
    impl_->output = std::move(output);
    impl_->prepare(song, offsetMs);
    impl_->prepareOutput();
    if (update(volume) < 0) throw std::runtime_error("Empty audio");
}

AudioStream::~AudioStream() = default;

int AudioStream::update(int volume) {
    auto& audio = *impl_;
    XAUDIO2_VOICE_STATE state{};
    audio.source->GetState(&state);
    require<OutputError>(audio.source->SetVolume(static_cast<float>(std::clamp(volume,0,100)) / 100.0f), "Set music volume");
    for (int reads = 0; !audio.ended && state.BuffersQueued < audio.blocks.size() && reads < 32; ++reads) {
        auto& block = audio.blocks[audio.next];
        audio.decode(block);
        if (block.empty()) continue;
        if (volume>100) RadioGain(volume).boostPcm(block,audio.format.nChannels);
        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = static_cast<UINT32>(block.size());
        buffer.pAudioData = block.data();
        require<OutputError>(audio.source->SubmitSourceBuffer(&buffer), "Enqueue music");
        audio.next = (audio.next + 1) % audio.blocks.size();
        ++state.BuffersQueued;
    }
    if (!audio.started && state.BuffersQueued) {
        require<OutputError>(audio.source->Start(), "Start local track");
        audio.started = true;
    }
    if (audio.ended && !state.BuffersQueued) return -1;
    if (audio.previousSamples != state.SamplesPlayed) {
        audio.previousSamples = state.SamplesPlayed;
        audio.lastActivity = GetTickCount64();
    }
    if (GetTickCount64() - audio.lastActivity > 5000) throw OutputError("Audio output stalled");
    return static_cast<int>(audio.origin + state.SamplesPlayed * 1000 / audio.format.nSamplesPerSec);
}

}
