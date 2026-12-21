#include "network-decoder.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>
#include <wrl/client.h>
#include <cmath>
#include <algorithm>
#include <stdexcept>

namespace radio_subtitles::local::net {
namespace {
using Microsoft::WRL::ComPtr;
void check(HRESULT hr, const char* step) {
    if (FAILED(hr)) {
        char detail[120]{};
        std::snprintf(detail,sizeof(detail),"%s (0x%08lX)",step,hr);
        throw std::runtime_error(detail);
    }
}

struct Frame {
    unsigned bytes{}, rate{}, channels{}, bitrate{}, samples{}, skip{};
    bool aac() const { return skip != 0; }
};

// 直播地址可以没有后缀。检查帧头并按完整帧送解码器，保留跨网络包的尾部。
Frame inspect(const BYTE* p) {
    if (p[0] != 255) return {};
    if ((p[1] & 0xf6) == 0xf0) {
        constexpr unsigned rates[]{96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
        const unsigned idx = (p[2] >> 2) & 15;
        const unsigned ch = ((p[2] & 1u) << 2) | (p[3] >> 6);
        const unsigned n = ((p[3] & 3u) << 11) | (p[4] << 3) | (p[5] >> 5);
        const unsigned skip = (p[1] & 1) ? 7 : 9;
        if (idx >= std::size(rates) || !ch || ch > 2 || n <= skip || (p[6]&3)) return {};
        return {n,rates[idx],ch,n * rates[idx] / 128000,1024,skip};
    }
    if ((p[1]&0xe6) != 0xe2) return {};
    const auto version = (p[1]>>3)&3;
    const auto idx = (p[2]>>2)&3;
    const auto bit = p[2]>>4;
    if (version == 1 || idx == 3 || !bit || bit == 15) return {};
    constexpr unsigned rates[]{44100,48000,32000};
    constexpr unsigned high[]{0,32,40,48,56,64,80,96,112,128,160,192,224,256,320};
    constexpr unsigned low[]{0,8,16,24,32,40,48,56,64,80,96,112,128,144,160};
    const unsigned rate = rates[idx] >> (version==3 ? 0 : version==2 ? 1 : 2);
    const unsigned kbps = version==3 ? high[bit] : low[bit];
    return {(version==3 ? 144000 : 72000)*kbps/rate+((p[2]>>1)&1),rate,
            p[3]>=192 ? 1u : 2u,kbps,version==3 ? 1152u : 576u,0};
}

ComPtr<IMFSample> sample(DWORD size, const BYTE* data = nullptr) {
    ComPtr<IMFSample> result;
    ComPtr<IMFMediaBuffer> buffer;
    check(MFCreateSample(&result),"MF sample");
    check(MFCreateMemoryBuffer(size,&buffer),"MF buffer");
    if (data) {
        BYTE* dest{};
        check(buffer->Lock(&dest,nullptr,nullptr),"MF input lock");
        memcpy(dest,data,size);
        check(buffer->Unlock(),"MF input unlock");
        check(buffer->SetCurrentLength(size),"MF input length");
    }
    check(result->AddBuffer(buffer.Get()),"MF add buffer");
    return result;
}

ComPtr<IMFTransform> findDecoder(GUID subtype) {
    IMFActivate** list{};
    UINT32 count{};
    MFT_REGISTER_TYPE_INFO type{MFMediaType_Audio,subtype};
    check(MFTEnumEx(MFT_CATEGORY_AUDIO_DECODER,MFT_ENUM_FLAG_SYNCMFT|MFT_ENUM_FLAG_SORTANDFILTER,
                    &type,nullptr,&list,&count),"Find audio decoder");
    ComPtr<IMFTransform> decoder;
    HRESULT hr = MF_E_TOPO_CODEC_NOT_FOUND;
    for (UINT32 i=0;i<count;++i) {
        if (!decoder) hr=list[i]->ActivateObject(IID_PPV_ARGS(&decoder));
        list[i]->Release();
    }
    CoTaskMemFree(list);
    check(hr,"Windows audio decoder unavailable");
    return decoder;
}
}

struct Decoder::Impl {
    explicit Impl(Sink& output) : sink(output) {}
    Sink& sink;
    std::vector<BYTE> pending;
    ComPtr<IMFTransform> decoder;
    Frame input{};
    DWORD rate{}, channels{}, capacity{};
    unsigned phase{}, lost{};
    LONGLONG time{};
    MixerBlock block{};
    float lastL{},lastR{};

    void chooseOutput() {
        for (DWORD i=0;i<80;++i) {
            ComPtr<IMFMediaType> type;
            check(decoder->GetOutputAvailableType(0,i,&type),"Get PCM format");
            GUID subtype{};
            UINT32 bits{},hz{},ch{};
            if (FAILED(type->GetGUID(MF_MT_SUBTYPE,&subtype)) || subtype!=MFAudioFormat_PCM ||
                FAILED(type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,&bits)) || bits!=16 ||
                FAILED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS,&ch)) || ch<1 || ch>2 ||
                FAILED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&hz)) || hz<7350 || hz>96000) continue;
            check(decoder->SetOutputType(0,type.Get(),0),"Set PCM format");
            MFT_OUTPUT_STREAM_INFO info{};
            check(decoder->GetOutputStreamInfo(0,&info),"Get output buffer size");
            capacity = std::max<DWORD>(info.cbSize,32768);
            channels=ch;
            rate=hz;
            phase=0;
            return;
        }
        throw std::runtime_error("No 16-bit mono/stereo output");
    }

    void prepare(Frame f,const BYTE* p) {
        const auto subtype = f.aac() ? MFAudioFormat_AAC : MFAudioFormat_MP3;
        decoder = findDecoder(subtype);
        ComPtr<IMFMediaType> t;
        check(MFCreateMediaType(&t),"MF media type");
        check(t->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio),"MF audio type");
        check(t->SetGUID(MF_MT_SUBTYPE,subtype),"MF codec");
        check(t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,f.rate),"MF sample rate");
        check(t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,f.channels),"MF channels");
        check(t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,f.bitrate*125),"MF bitrate");
        if (f.aac()) {
            // 由 ADTS 还原 AudioSpecificConfig，解码器可在解析 SBR 后更改输出采样率。
            BYTE config[14]{};
            config[2]=0xfe;
            config[12]=static_cast<BYTE>(((1+(p[2]>>6))<<3)|((p[2]>>3)&7));
            config[13]=static_cast<BYTE>(((p[2]&4)<<5)|(f.channels<<3));
            check(t->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE,0),"AAC payload");
            check(t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16),"AAC bit depth");
            check(t->SetBlob(MF_MT_USER_DATA,config,sizeof(config)),"AAC configuration");
        } else {
            check(t->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,1),"MP3 alignment");
        }
        check(decoder->SetInputType(0,t.Get(),0),"Set compressed format");
        chooseOutput();
        check(decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0),"MF stream start");
        check(decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0),"MF stream begin");
        input=f;
        sink.format(f.aac() ? "AAC" : "MP3",static_cast<int>(f.bitrate));
    }

    void pcm(IMFSample* result) {
        ComPtr<IMFMediaBuffer> buffer;
        check(result->ConvertToContiguousBuffer(&buffer),"PCM output");
        BYTE* data{};
        DWORD length{};
        check(buffer->Lock(&data,nullptr,&length),"PCM lock");
        std::vector<short> samples(length/2);
        if (length) memcpy(samples.data(),data,samples.size()*2);
        check(buffer->Unlock(),"PCM unlock");
        for (size_t i=0;i+channels<=samples.size();i+=channels) {
            const float l=samples[i]/32768.f,r=samples[i+channels-1]/32768.f;
            while (phase<MIX_RATE) {
                const float k=static_cast<float>(phase)/MIX_RATE;
                block.left[block.valid]=std::lerp(lastL,l,k);
                block.right[block.valid]=std::lerp(lastR,r,k);
                if (++block.valid==MIX_FRAMES) { sink.write(block); block.valid=0; }
                phase+=rate;
            }
            phase-=MIX_RATE;
            lastL=l;lastR=r;
        }
    }

    void decode(Frame f,const BYTE* p) {
        if (!decoder || f.rate!=input.rate || f.channels!=input.channels || f.aac()!=input.aac()) prepare(f,p);
        auto chunk=sample(f.bytes-f.skip,p+f.skip);
        const auto duration=10000000LL*f.samples/f.rate;
        check(chunk->SetSampleTime(time),"MF sample time");
        check(chunk->SetSampleDuration(duration),"MF sample duration");
        time+=duration;
        check(decoder->ProcessInput(0,chunk.Get(),0),"Decode stream");
        for (int i=0;i<32;++i) {
            auto out=sample(capacity);
            MFT_OUTPUT_DATA_BUFFER b{0,out.Get(),0,nullptr};
            DWORD flags{};
            const HRESULT hr=decoder->ProcessOutput(0,1,&b,&flags);
            if (b.pEvents) b.pEvents->Release();
            if (hr==MF_E_TRANSFORM_NEED_MORE_INPUT) return;
            if (hr==MF_E_TRANSFORM_STREAM_CHANGE) { chooseOutput();continue; }
            check(hr,"Read decoded PCM");
            pcm(out.Get());
        }
        throw std::runtime_error("Decoder output stalled");
    }
};

Decoder::Decoder(Sink& sink):impl_(std::make_unique<Impl>(sink)) {}
Decoder::~Decoder()=default;
void Decoder::push(std::span<const BYTE> data) {
    auto& x=*impl_;
    auto& buf=x.pending;
    buf.insert(buf.end(),data.begin(),data.end());
    size_t pos=0;
    while (buf.size()-pos>=7 && !x.sink.cancelled()) {
        const auto* p=buf.data()+pos;
        const auto f=inspect(p);
        if (!f.bytes) {
            if (++x.lost>131072) throw std::runtime_error("Not a supported MP3 or ADTS AAC stream");
            ++pos;
            continue;
        }
        if (buf.size()-pos<f.bytes+7) break;
        if (!x.decoder || x.lost) {
            const auto next=inspect(p+f.bytes);
            if (!next.bytes || next.aac()!=f.aac() || next.rate!=f.rate) {++pos;continue;}
        }
        x.lost=0;
        x.decode(f,p);
        pos+=f.bytes;
    }
    buf.erase(buf.begin(),buf.begin()+pos);
}
}
