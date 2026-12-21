#include "network-radio.h"
#include <json.hpp>
#include <algorithm>
#include <fstream>
#include <set>

namespace radio_subtitles::local::net {
using Json = nlohmann::json;
namespace {
Json readFile(const fs::path& file) {
    if (!fs::exists(file)) return Json::object();
    if (fs::file_size(file) > 2 * 1024 * 1024) throw std::runtime_error("Radio config exceeds 2 MB");
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open radio config");
    auto doc = Json::parse(input, nullptr, false);
    if (!doc.is_object() || doc.value("version", 1) != 1) throw std::runtime_error("Invalid radio config or version");
    return doc;
}
void checkText(std::string_view s, size_t limit) {
    if (s.empty() || s.size() > limit || std::any_of(s.begin(),s.end(),[](unsigned char c){ return c < 32 || c == 127; }))
        throw std::runtime_error("Invalid or missing station field");
}
bool proxyMode(std::string_view v) {
    return v == "direct" || v == "system" || v == "http" || v == "socks5";
}
Options settings(const Json& j) {
    const auto p = j.value("proxy", Json::object());
    Options v;
    v.mode = p.value("mode", v.mode);
    v.enabled = p.value("enabled",false);
    v.host = p.value("host", v.host);
    v.port = p.value("port", v.port);
    v.timeout = j.value("connectTimeoutMs", v.timeout);
    v.buffer = j.value("bufferMs", v.buffer);
    checkText(v.host, 255);
    if (!proxyMode(v.mode) || v.host.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:[]") != v.host.npos ||
        v.port < 1 || v.port > 65535 || v.timeout < 1000 || v.timeout > 60000 || v.buffer < 250 || v.buffer > 5000)
        throw std::runtime_error("Invalid proxy, buffer or timeout");
    return v;
}
// 频道显式指定的路径最优先；只有“跟随”才读取分组，未配置分组时沿用全局。
void resolveProxy(Station& s,const Options& global,const Json& rule) {
    s.resolved=global;
    if (s.proxy!="inherit" || rule.is_null()) return;
    const auto mode=rule.value("mode","inherit");
    if (mode=="inherit") return;
    // 旧分组的独立服务器只保留走代理的意图，所有请求共用全局服务器。
    if (mode=="direct") s.proxy="direct";
    else if (mode=="proxy" || proxyMode(mode)) s.proxy="proxy";
    else throw std::runtime_error("Invalid group proxy policy");
}
Station parseStation(const Json& row) {
    Station s;
    s.id = row.at("id").get<std::string>();
    s.name = row.at("name").get<std::string>();
    s.description = row.value("description",std::string{});
    s.url = row.at("url").get<std::string>();
    s.proxy = row.value("proxy", s.proxy);
    checkText(s.id, 100);
    if (s.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != s.id.npos)
        throw std::runtime_error("Invalid station ID");
    checkText(s.name, 240);
    validateUrl(s.url);
    if (s.proxy != "direct" && s.proxy != "inherit" && s.proxy != "proxy") throw std::runtime_error("Invalid station proxy");
    if (row.contains("headers")) s.headers = row.at("headers").get<decltype(s.headers)>();
    if (s.headers.size() > 16) throw std::runtime_error("Too many station headers");
    for (const auto& [key, value] : s.headers) {
        checkText(key, 64);
        checkText(value, 1024);
        if (key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != key.npos)
            throw std::runtime_error("Invalid header name");
        for (const char* reserved : {"Host","Cookie","Proxy-Authorization","Authorization","Content-Length",
             "Transfer-Encoding","Connection","Icy-MetaData","Range","Accept-Encoding","Proxy-Connection"})
            if (!_stricmp(key.c_str(), reserved)) throw std::runtime_error("Reserved or credential header");
    }
    return s;
}
}

void validateUrl(std::string_view url) {
    checkText(url, 4096);
    const auto start = url.find("://");
    if ((url.substr(0,start) != "http" && url.substr(0,start) != "https") || start == url.npos ||
        url.find_first_of(" \\") != url.npos)
        throw std::runtime_error("Use an HTTP(S) stream URL");
    const auto host = url.substr(start+3, url.find_first_of("/?#", start+3) - start - 3);
    if (host.empty() || host.find('@') != host.npos) throw std::runtime_error("Empty host or credentials in URL");
}

Catalog readCatalog(const fs::path& dir) {
    Catalog out;
    out.options = settings(readFile(dir / "network.json"));
    auto user = readFile(dir / "stations.json");
    if (!user.contains("stations")) return out;
    const auto& list=user.at("stations");
    if (!list.is_array() || list.size()>4096) throw std::runtime_error("Invalid station list");
    std::set<std::string> seen;
    const auto rules=user.value("groupProxies",Json::object());
    if (!rules.is_object()) throw std::runtime_error("Invalid group proxy configuration");
    for (const auto& row:list) {
        try {
            if (!row.value("enabled",true)) continue;
            auto station=parseStation(row);
            const auto group=row.value("group","默认分组");
            resolveProxy(station,out.options,rules.value(group,Json{}));
            if (!seen.insert(station.id).second) throw std::runtime_error("Duplicate station ID");
            out.stations.push_back(std::move(station));
        } catch(const std::exception& e) {
            ++out.skipped;
            logError(std::string("Skipping invalid station: ")+e.what());
        }
    }
    return out;
}

const Station* Catalog::select(std::string_view id, int step) const {
    if (stations.empty()) return nullptr;
    auto it=std::find_if(stations.begin(),stations.end(),[&](const Station& s){return s.id==id;});
    const size_t count=stations.size();
    size_t i=it==stations.end()?0:static_cast<size_t>(it-stations.begin());
    if (step) i=step<0?(i+count-1)%count:(i+1)%count;
    return &stations[i];
}

std::pair<Station, Options> parsePreview(std::string_view input) {
    const auto doc = Json::parse(input,nullptr,false);
    if (!doc.is_object()) throw std::runtime_error("Invalid preview configuration");
    auto station=parseStation(doc.at("station"));
    resolveProxy(station,settings(doc.at("network")),doc.value("groupProxy",Json{}));
    return {station,station.resolved};
}
}
