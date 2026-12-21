#include "network-hls.h"
#include "language.h"
#include <curl/curl.h>
#include <winhttp.h>
#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace radio_subtitles::local::net {
namespace {
std::string_view strip(std::string_view s) {
    const auto a=s.find_first_not_of(" \t\r\n");
    return a==s.npos ? std::string_view{} : s.substr(a,s.find_last_not_of(" \r\n\t")-a+1);
}
std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c:out) if (c>='A' && c<='Z') c+=32;
    return out;
}
int number(std::string_view s) {
    int n{};
    return std::from_chars(s.data(),s.data()+s.size(),n).ec==std::errc{} ? n : 0;
}

std::string systemProxy(bool tls) {
    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG c{};
    if (!WinHttpGetIEProxyConfigForCurrentUser(&c)) throw std::runtime_error("Cannot read Windows proxy");
    const std::wstring spec=c.lpszProxy ? c.lpszProxy : L"";
    const bool automatic=c.lpszAutoConfigUrl!=nullptr;
    GlobalFree(c.lpszAutoConfigUrl);
    GlobalFree(c.lpszProxy);
    GlobalFree(c.lpszProxyBypass);
    if (spec.empty() && automatic) throw std::runtime_error(radio_ui::pick("当前系统使用 PAC，请改用手动代理", "PAC is unsupported. Use a manual proxy."));
    std::string_view scheme=tls ? "https" : "http";
    auto text=utf8(spec);
    std::string_view rest=text;
    while (!rest.empty()) {
        const auto n=rest.find(';');
        const auto part=strip(rest.substr(0,n));
        const auto eq=part.find('=');
        if (eq==part.npos) return std::string(part);
        if (part.substr(0,eq)==scheme) return std::string(part.substr(eq+1));
        if (n==rest.npos) break;
        rest.remove_prefix(n+1);
    }
    return {};
}
std::string proxy(const Station& s,const Options& o,std::string_view url) {
    if (s.proxy=="inherit" && !o.enabled) return {};
    if (s.proxy=="proxy" && o.mode=="direct") throw std::runtime_error(radio_ui::pick("请先配置代理服务器", "Set up a proxy server first."));
    const auto& mode=(s.proxy=="inherit" || s.proxy=="proxy") ? o.mode : s.proxy;
    if (mode=="direct") return {};
    if (mode=="system") {
        auto endpoint=systemProxy(url.starts_with("https:"));
        if (endpoint.empty()) throw std::runtime_error(radio_ui::pick("未配置 Windows 手动代理", "No Windows manual proxy set."));
        return endpoint;
    }
    return (mode=="http" ? "http://" : "socks5h://")+o.host+":"+std::to_string(o.port);
}

struct Transfer {
    explicit Transfer(Sink& target):sink(target),decoder(sink) {}
    Sink& sink;
    Decoder decoder;
    std::exception_ptr error;
    std::string meta, list, contentType, charset;
    unsigned interval{},remaining{},metaBytes{};
    size_t limit{};
    int status{};
    bool first=true,playlist=false;
    curl_slist* headers{};
    ~Transfer(){curl_slist_free_all(headers);}
    void append(const std::string& line) {
        auto* h=curl_slist_append(headers,line.c_str());
        if (!h) throw std::bad_alloc();
        headers=h;
    }
    void header(std::string_view line) {
        if (line.starts_with("HTTP/") || line.starts_with("ICY ")) {
            status=number(strip(line.substr(line.find(' ')+1)));
            interval=remaining=0;
            contentType.clear();
            charset.clear();
            return;
        }
        const auto colon=line.find(':');
        if (colon==line.npos) return;
        auto key=lower(strip(line.substr(0,colon)));
        auto value=strip(line.substr(colon+1));
        if (key=="content-type") {
            contentType=lower(value);
            const auto pos=contentType.find("charset=");
            if (pos!=contentType.npos && charset.empty()) charset=strip(contentType.substr(pos+8));
        }
        if (key=="icy-charset") charset=lower(value);
        if (key=="icy-metaint") {
            const int n=number(value);
            if (n<=0 || n>16*1024*1024) throw std::runtime_error("Invalid ICY interval");
            interval=remaining=static_cast<unsigned>(n);
        }
    }

    void title() {
        const auto pos=lower(meta).find("streamtitle='");
        if (pos==meta.npos) return;
        auto text=meta.substr(pos+13);
        text.resize(std::min({text.find("';"),text.find('\0'),text.size()}));
        for (auto& c:text) if (static_cast<unsigned char>(c)<32) c=' ';
        auto encoding=strip(charset);
        if (encoding.starts_with('"')) encoding.remove_prefix(1);
        sink.metadata(decodeIcyTitle(strip(text),encoding.substr(0,encoding.find_first_of("\"; "))));
    }

    // ICY 长度字节及元数据本身都可能横跨多个回调。
    void audio(std::span<const BYTE> data) {
        if (!interval) { decoder.push(data); return; }
        while (!data.empty()) {
            if (remaining) {
                auto n=std::min<size_t>(remaining,data.size());
                decoder.push(data.first(n));
                data=data.subspan(n);
                remaining-=static_cast<unsigned>(n);
            } else if (metaBytes) {
                auto n=std::min<size_t>(metaBytes,data.size());
                meta.append(reinterpret_cast<const char*>(data.data()),n);
                data=data.subspan(n);
                metaBytes-=static_cast<unsigned>(n);
                if (!metaBytes) { title(); remaining=interval; }
            } else {
                meta.clear();
                metaBytes=data.front()*16;
                data=data.subspan(1);
                if (!metaBytes) remaining=interval;
            }
        }
    }

    void body(std::string_view s) {
        if (status>=300) return;
        if (limit) {
            if (list.size()+s.size()>limit) throw std::runtime_error("Response too large");
            list+=s;
            return;
        }
        if (first) {
            first=false;
            if (contentType.starts_with("text/html") || contentType.starts_with("application/json"))
                throw std::runtime_error("Expected audio, received web page or JSON");
            playlist=contentType.find("mpegurl")!=contentType.npos || contentType.find("scpls")!=contentType.npos ||
                s.starts_with("#EXTM3U") || s.starts_with("[playlist]") || s.starts_with("https://") || s.starts_with("http://");
        }
        if (playlist) {
            if (list.size()+s.size()>65536) throw std::runtime_error("Playlist too large");
            list+=s;
        } else audio({reinterpret_cast<const BYTE*>(s.data()),s.size()});
    }
    std::string resolve() {
        std::string_view rest=list;
        while (!rest.empty()) {
            auto n=rest.find('\n');
            auto part=strip(rest.substr(0,n));
            if (lower(part.substr(0,4))=="file" && part.find('=')!=part.npos) part=strip(part.substr(part.find('=')+1));
            if (part.starts_with("http://") || part.starts_with("https://")) return std::string(part);
            if (n==rest.npos) break;
            rest.remove_prefix(n+1);
        }
        throw std::runtime_error("No direct stream in playlist");
    }
};

template<bool Header> size_t callback(char* bytes,size_t size,size_t count,void* context) noexcept {
    auto& t=*static_cast<Transfer*>(context);
    if (t.sink.cancelled()) return 0;
    try {
        std::string_view line(bytes,size*count);
        if constexpr (Header) t.header(line);
        else t.body(line);
        return line.size();
    } catch (...) {
        t.error=std::current_exception();
        return 0;
    }
}

void check(CURLcode code) {
    if (code!=CURLE_OK) throw std::runtime_error(curl_easy_strerror(code));
}
void perform(CURL* handle,Transfer& t) {
    std::unique_ptr<CURLM,decltype(&curl_multi_cleanup)> multi(curl_multi_init(),curl_multi_cleanup);
    if (!multi || curl_multi_add_handle(multi.get(),handle)!=CURLM_OK) throw std::runtime_error("Cannot start request");
    int active=1,left{};
    CURLMcode code=CURLM_OK;
    while (active && !t.sink.cancelled() && code==CURLM_OK) {
        code=curl_multi_perform(multi.get(),&active);
        if (active && code==CURLM_OK) code=curl_multi_poll(multi.get(),nullptr,0,80,nullptr);
    }
    auto* msg=curl_multi_info_read(multi.get(),&left);
    const auto result=msg && msg->msg==CURLMSG_DONE ? msg->data.result : CURLE_ABORTED_BY_CALLBACK;
    curl_multi_remove_handle(multi.get(),handle);
    if (t.sink.cancelled()) return;
    if (t.error) std::rethrow_exception(t.error);
    if (code!=CURLM_OK) throw std::runtime_error(curl_multi_strerror(code));
    if (t.status>=400) throw std::runtime_error("HTTP "+std::to_string(t.status));
    check(result);
}
}

static void request(const Station& station,const Options& options,Transfer& t,std::string& url,bool headers) {
    static const auto init=curl_global_init(CURL_GLOBAL_DEFAULT);
    check(init);
        validateUrl(url);
        std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> h(curl_easy_init(),curl_easy_cleanup);
        if (!h) throw std::runtime_error("Cannot initialize HTTP");
        auto set=[&](CURLoption key,auto value){check(curl_easy_setopt(h.get(),key,value));};
        if (!t.limit) t.append("Icy-MetaData: 1");
        else set(CURLOPT_TIMEOUT_MS,static_cast<long>(options.timeout+12000));
        if (headers) for (const auto& [key,value]:station.headers) t.append(key+": "+value);
        char ok[]="ICY 200 OK";
        curl_slist aliases{ok,nullptr};
        set(CURLOPT_HTTP200ALIASES,&aliases);
        set(CURLOPT_URL,url.c_str());
        set(CURLOPT_PROTOCOLS_STR,"http,https");
        set(CURLOPT_REDIR_PROTOCOLS_STR,"http,https");
        set(CURLOPT_DISALLOW_USERNAME_IN_URL,1L);
        set(CURLOPT_FOLLOWLOCATION,1L);
        set(CURLOPT_MAXREDIRS,5L);
        set(CURLOPT_HTTP_VERSION,static_cast<long>(CURL_HTTP_VERSION_1_1));
        set(CURLOPT_PROXY,proxy(station,options,url).c_str());
        set(CURLOPT_NOPROXY,"");
        set(CURLOPT_CONNECTTIMEOUT_MS,static_cast<long>(options.timeout));
        set(CURLOPT_LOW_SPEED_LIMIT,256L);
        set(CURLOPT_LOW_SPEED_TIME,12L);
        set(CURLOPT_USERAGENT,"RadioSubtitles/1.0");
        set(CURLOPT_HTTPHEADER,t.headers);
        set(CURLOPT_HEADERFUNCTION,callback<true>);
        set(CURLOPT_HEADERDATA,&t);
        set(CURLOPT_WRITEFUNCTION,callback<false>);
        set(CURLOPT_WRITEDATA,&t);
        perform(h.get(),t);
        char* actual{};
        check(curl_easy_getinfo(h.get(),CURLINFO_EFFECTIVE_URL,&actual));
        if (actual) url=actual;
}

std::string fetch(const Station& station,const Options& options,Sink& sink,std::string& url,size_t limit) {
    Transfer t(sink);
    t.limit=limit;
    request(station,options,t,url,true);
    return std::move(t.list);
}

void receive(const Station& station,const Options& options,Sink& sink) {
    auto url=station.url;
    for (unsigned hops=0;hops<3;++hops) {
        Transfer t(sink);
        request(station,options,t,url,!hops);
        if (sink.cancelled()) return;
        if (!t.playlist) throw std::runtime_error("Stream ended");
        if (t.list.find("#EXT-X-")!=std::string::npos)
            return livePlaylist(station,options,sink,url,std::move(t.list));
        url=t.resolve();
    }
    throw std::runtime_error("Too many nested playlists");
}
}
