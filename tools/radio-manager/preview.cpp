#include "network-hls.h"
#include "local-audio.h"
#include "station-volumes.h"
using namespace radio_subtitles::local;

extern "C" void logLine(const char* line) { OutputDebugStringA(line); }
extern "C" __declspec(dllexport) int SaveStationVolume(const wchar_t* folder,const wchar_t* id,
    int value,wchar_t* error) noexcept {
    try {
        net::saveVolume(folder,utf8(id),value);
        return 0;
    } catch(const std::exception& ex) {
        logLine(ex.what());
        if (!MultiByteToWideChar(CP_UTF8,0,ex.what(),-1,error,1024))
            wcscpy_s(error,1024,L"Cannot save station volume");
        return 1;
    }
}

using Cancel=int (*)();
struct DirectorySink final : net::Sink {
    Cancel stop{};
    void write(const MixerBlock&) override {}
    void metadata(std::string) override {}
    void format(const char*,int) override {}
    bool cancelled() const override { return stop()!=0; }
};

// 目录请求使用与播放器相同的代理实现，支持取消和响应大小限制。
extern "C" __declspec(dllexport) int BrowseRadio(const wchar_t* input,Cancel cancel,
    void (*reply)(const char*,int),wchar_t* error) noexcept {
    try {
        auto [station,options]=net::parsePreview(utf8(input));
        DirectorySink sink;
        sink.stop=cancel;
        auto url=station.url;
        auto bytes=net::fetch(station,options,sink,url,2*1024*1024);
        if (!sink.cancelled()) reply(bytes.data(),static_cast<int>(bytes.size()));
        return 0;
    } catch(const std::exception& e) {
        logLine(e.what());
        if (!MultiByteToWideChar(CP_UTF8,0,e.what(),-1,error,1024))
            wcscpy_s(error,1024,L"目录请求失败");
        return 1;
    }
}

// 首个有效 PCM 块即可确认解码成功，不创建播放设备，也不重连。
struct ProbeSink final : net::Sink {
    Cancel stop{};
    bool ready=false;
    std::string encoding;
    void write(const MixerBlock& block) override { if (block.valid) ready=true; }
    void metadata(std::string) override {}
    void format(const char* codec,int) override { encoding=codec; }
    bool cancelled() const override { return ready || stop()!=0; }
};

extern "C" __declspec(dllexport) int ProbeRadio(const wchar_t* input,Cancel cancel,wchar_t* result) noexcept {
    try {
        auto [station,options]=net::parsePreview(utf8(input));
        MediaRuntime runtime;
        ProbeSink sink;
        sink.stop=cancel;
        net::receive(station,options,sink);
        if (!sink.ready) {
            if (sink.cancelled()) return 2;
            throw std::runtime_error("未收到有效音频");
        }
        wcscpy_s(result,1024,wide(sink.encoding).c_str());
        return 0;
    } catch(const std::exception& e) {
        logLine(e.what());
        if (!MultiByteToWideChar(CP_UTF8,0,e.what(),-1,result,1024))
            wcscpy_s(result,1024,L"音频检测失败");
        return 1;
    }
}

using Report = int (*)(const wchar_t*, const wchar_t*, const wchar_t*, int);

// 由桌面工具的后台线程调用。空回调仅校验配置，试听与游戏共用网络和解码实现。
extern "C" __declspec(dllexport) int Preview(const wchar_t* input, Report report, wchar_t* error) noexcept {
    try {
        auto [station, options]=net::parsePreview(utf8(input));
        if (!report) return 0;
        MediaRuntime runtime;
        net::Monitor output;
        net::LiveStream stream(station,options,false);
        while (true) {
            auto info=stream.info();
            int volume=report(wide(info.status).c_str(),wide(info.title).c_str(),wide(info.codec).c_str(),info.live);
            if (volume<0) break;
            if (info.status.starts_with("连接失败") || info.status.starts_with("音频服务错误"))
                throw std::runtime_error(info.status);
            stream.volume(volume);
            output.pump(stream);
            Sleep(15);
        }
        return 0;
    } catch (const std::exception& e) {
        logLine(e.what());
        if (!MultiByteToWideChar(CP_UTF8,0,e.what(),-1,error,1024))
            wcscpy_s(error,1024,L"试听失败，请检查频道与声音设备");
        return 1;
    }
}
