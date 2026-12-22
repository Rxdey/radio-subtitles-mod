#include "station-volumes.h"
#include <json.hpp>
#include <fstream>
#include <stdexcept>

namespace radio_subtitles::local::net {
namespace {
constexpr auto FILE_NAME=L"station-volumes.json";
constexpr size_t SIZE_LIMIT=2*1024*1024;

void checkId(const std::string& id) {
    if (id.empty() || id.size()>100 ||
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")!=id.npos)
        throw std::runtime_error("Invalid station volume ID");
}

// 游戏和管理器共用同一个写入入口。独占锁只覆盖读、合并、原子替换。
struct VolumeLock {
    HANDLE handle;
    explicit VolumeLock(const fs::path& folder) {
        handle=CreateFileW((folder/L"station-volumes.lock").c_str(),GENERIC_WRITE,0,nullptr,
            OPEN_ALWAYS,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if (handle==INVALID_HANDLE_VALUE)
            throw std::system_error(static_cast<int>(GetLastError()),std::system_category(),"Station volume lock");
    }
    ~VolumeLock() { CloseHandle(handle); }
};
}

StationVolumes readVolumes(const fs::path& folder) {
    auto path=folder/FILE_NAME;
    if (!fs::exists(path)) return {};
    if (fs::file_size(path)>SIZE_LIMIT) throw std::runtime_error("Station volumes exceed 2 MB");
    std::ifstream input(path,std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read station volumes");
    auto doc=nlohmann::json::parse(input);
    if (!doc.is_object()) throw std::runtime_error("Invalid station volume map");
    StationVolumes levels;
    for (const auto& [id,value]:doc.items()) {
        checkId(id);
        if (!value.is_number_integer() || value<0 || value>MAX_RADIO_VOLUME)
            throw std::runtime_error("Invalid station volume: "+id);
        levels.emplace(id,value.get<int>());
    }
    return levels;
}

StationVolumes saveVolume(const fs::path& folder,const std::string& id,int level) {
    checkId(id);
    if (level<FOLLOW_GLOBAL || level>MAX_RADIO_VOLUME) throw std::runtime_error("Invalid station volume");
    fs::create_directories(folder);
    const VolumeLock lock(folder);
    auto levels=readVolumes(folder);
    if (level==FOLLOW_GLOBAL) levels.erase(id);
    else levels[id]=level;
    const auto content=nlohmann::json(levels).dump(2);
    if (content.size()>SIZE_LIMIT) throw std::runtime_error("Station volumes exceed 2 MB");
    const auto temp=folder/L"station-volumes.json.tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    out<<content;
    out.close();
    if (!out) throw std::runtime_error("Cannot save station volumes");
    if (!MoveFileExW(temp.c_str(),(folder/FILE_NAME).c_str(),MOVEFILE_REPLACE_EXISTING))
        throw std::system_error(static_cast<int>(GetLastError()),std::system_category(),"Replace station volumes");
    return levels;
}
}
