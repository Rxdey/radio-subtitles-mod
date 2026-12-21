#include "network-hls.h"
#include <curl/curl.h>
#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace radio_subtitles::local::net {
namespace {
using Bytes=std::span<const BYTE>;
std::string resolve(const std::string& base,std::string path) {
    std::unique_ptr<CURLU,decltype(&curl_url_cleanup)> handle(curl_url(),curl_url_cleanup);
    char* value{};
    if (!handle || curl_url_set(handle.get(),CURLUPART_URL,base.c_str(),0) ||
        curl_url_set(handle.get(),CURLUPART_URL,path.c_str(),CURLU_DISALLOW_USER) ||
        curl_url_get(handle.get(),CURLUPART_URL,&value,0))
        throw std::runtime_error("Invalid HLS address");
    std::unique_ptr<char,decltype(&curl_free)> text(value,curl_free);
    validateUrl(text.get());
    return text.get();
}
struct Playlist {
    std::string variant;
    std::vector<std::string> segments;
    long long sequence=-1;
    bool end=false;
};
long long integer(std::string_view line) {
    long long value{};
    if (std::from_chars(line.data(),line.data()+line.size(),value).ec!=std::errc{} ||
        value<0 || value>0x3fffffffffffffffLL) throw std::runtime_error("Bad HLS sequence");
    return value;
}
Playlist parse(const std::string& url,std::string_view list) {
    Playlist out;
    bool variant=false;
    long long rate=0,best=0;
    while (!list.empty()) {
        auto n=list.find('\n');
        auto line=list.substr(0,n);
        list.remove_prefix(n==list.npos?list.size():n+1);
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.empty()) continue;
        if (line.starts_with("#EXT-X-KEY:") && line.find("METHOD=NONE")==line.npos)
            throw std::runtime_error("Encrypted HLS unsupported");
        if (line.starts_with("#EXT-X-BYTERANGE") || line.starts_with("#EXT-X-MAP"))
            throw std::runtime_error("Fragmented MP4 / byte ranges unsupported");
        if (line.starts_with("#EXT-X-MEDIA-SEQUENCE:")) out.sequence=integer(line.substr(22));
        if (line.starts_with("#EXT-X-ENDLIST")) out.end=true;
        if (line.starts_with("#EXT-X-STREAM-INF:")) {
            variant=true;
            auto pos=line.find("BANDWIDTH=");
            rate=pos==line.npos?1:integer(line.substr(pos+10));
        }
        if (line.starts_with("#EXT-X-MEDIA:") && line.find("TYPE=AUDIO")!=line.npos) {
            auto pos=line.find("URI=\"");
            if (pos!=line.npos) {
                auto media=line.substr(pos+5);
                out.variant=resolve(url,std::string(media.substr(0,media.find('"'))));
                return out;
            }
        }
        if (line.front()=='#') continue;
        if (variant) {
            // 没有独立音轨时选带宽较小的变体，避免下载不需要的高清视频。
            if (!best || rate<best) {out.variant=resolve(url,std::string(line));best=rate;}
            variant=false;
        } else out.segments.push_back(resolve(url,std::string(line)));
    }
    if (out.variant.empty() && out.segments.empty()) throw std::runtime_error("Empty HLS playlist");
    return out;
}

// MPEG-TS 每包 188 字节。跟随首个音频 PES 的 PID，跳过时间戳、填充和其他音轨。
class AudioPackets {
    int audio=-1;
    int continuity=-1;
    bool accepting=false;
public:
    void push(Bytes data,Decoder& decoder) {
        if (data.size()<376 || data[0]!=0x47 || data[188]!=0x47) {
            decoder.push(data);
            return;
        }
        while (data.size()>=188) {
            auto p=data.first(188);
            data=data.subspan(188);
            if (p[0]!=0x47) throw std::runtime_error("Invalid TS packet");
            if ((p[1]&0x80) || !(p[3]&0x10)) continue;
            const int pid=((p[1]&31)<<8)|p[2];
            const size_t skip=(p[3]&0x20)?5u+p[4]:4u;
            if (skip>=188) continue;
            auto payload=p.subspan(skip);
            const bool start=(p[1]&0x40)!=0;
            const int counter=p[3]&15;
            if (start && payload.size()>=9 && !payload[0] && !payload[1] &&
                payload[2]==1 && (payload[3]&0xe0)==0xc0) {
                if (audio<0) audio=pid;
                if (pid!=audio) continue;
                const size_t header=9u+payload[8];
                if (header>payload.size()) throw std::runtime_error("Split PES header");
                payload=payload.subspan(header);
                accepting=true;
            } else if (pid==audio && (start || counter!=((continuity+1)&15))) accepting=false;
            if (pid!=audio || !accepting) continue;
            continuity=counter;
            decoder.push(payload);
        }
        if (audio<0) throw std::runtime_error("HLS TS audio not found");
    }
};
void waitFor(Sink& sink,int ms) {
    for (int i=0;i<ms && !sink.cancelled();i+=50) Sleep(50);
}
std::string download(const Station& station,const Options& options,Sink& sink,std::string& url,size_t limit) {
    for(int i=0;;++i) {
        try {return fetch(station,options,sink,url,limit);}
        catch(const std::exception& e) {
            if(i>=2 || sink.cancelled()) throw;
            logError(std::string("HLS retry: ")+e.what());
            waitFor(sink,300*(i+1));
        }
    }
}
}

void livePlaylist(const Station& station,const Options& options,Sink& sink,std::string url,std::string list) {
    Decoder decoder(sink);
    AudioPackets audio;
    long long last=-1;
    std::string previous;
    int stale=0,depth=0;
    while (!sink.cancelled()) {
        auto current=parse(url,list);
        if (!current.variant.empty()) {
            if (++depth>3) throw std::runtime_error("Too many HLS variants");
            url=current.variant;
        } else {
            auto& parts=current.segments;
            size_t first=0;
            if (previous.empty() && !current.end) first=parts.size()-1;
            else if (current.sequence>=0)
                first=static_cast<size_t>(std::max(0LL,last+1-current.sequence));
            else {
                auto it=std::find(parts.begin(),parts.end(),previous);
                if (it!=parts.end()) first=static_cast<size_t>(it-parts.begin())+1;
            }
            if (first>=parts.size()) {
                if (++stale>24) throw std::runtime_error("HLS playlist stalled");
                waitFor(sink,800);
            }
            for(size_t i=first;i<parts.size() && !sink.cancelled();++i) {
                auto part=parts[i];
                auto data=download(station,options,sink,part,12*1024*1024);
                if (sink.cancelled()) return;
                audio.push({reinterpret_cast<const BYTE*>(data.data()),data.size()},decoder);
                last=current.sequence+static_cast<long long>(i);
                previous=parts[i];
                stale=0;
            }
            if (current.end && !sink.cancelled()) throw std::runtime_error("HLS broadcast ended");
        }
        if (!sink.cancelled()) list=download(station,options,sink,url,256*1024);
    }
}
}
