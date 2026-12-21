#include "broadcast-player.h"
#include "settings-hud.h"
#include "local-audio.h"
#include "vicehook-api.h"
#include <algorithm>

namespace radio_subtitles::local {
namespace {
BOOL WINAPI pullBroadcast(void* data,unsigned tick,float* left,float* right,unsigned* count) noexcept {
    MixerBlock block{};
    if (!static_cast<net::LiveStream*>(data)->pull(tick,block)) return FALSE;
    std::copy_n(block.left.data(),MIX_FRAMES,left);
    std::copy_n(block.right.data(),MIX_FRAMES,right);
    *count=block.valid;
    return TRUE;
}
void status(std::wstring line) {
    const std::lock_guard lock(state.mutex);
    state.streamStatus=std::move(line);
}
}

void BroadcastPlayer::stop() {
    if (!stream_) return;
    // 先解除混音回调，再释放网络线程和播放设备，防止旧频道串音。
    if (native_) changeBroadcastFeed(stream_.get(),nullptr);
    monitor_.reset();
    stream_.reset();
    catalog_.reset();
    station_=nullptr;
    track_.reset();
    previous_.clear();
    status({});
}

Playback BroadcastPlayer::tick(const std::shared_ptr<const net::Catalog>& catalog,const Settings& options,ULONGLONG now) {
    const auto* channel=catalog->select(options.stationId);
    if (catalog_!=catalog || station_!=channel || native_!=options.nativeAudio || retry_!=options.reconnect) stop();
    if (!channel || now<retryAfter_) return {};
    try {
        if (!stream_) {
            catalog_=catalog;
            station_=channel;
            native_=options.nativeAudio;
            retry_=options.reconnect;
            stream_=std::make_unique<net::LiveStream>(*channel,channel->resolved,retry_);
            if (native_) changeBroadcastFeed(stream_.get(),pullBroadcast);
            else monitor_=std::make_unique<net::Monitor>();
        }
        stream_->volume(options.volume);
        if (monitor_) monitor_->pump(*stream_);
        const auto info=stream_->info();
        const auto line=info.live ? (options.streamInfo ? info.title : "") : info.status;
        if (!track_ || line!=previous_) {
            auto track=std::make_shared<SubtitleTrack>();
            const auto separator=line.find(" - ");
            if (info.live && separator!=line.npos && separator>0 && separator+3<line.size()) {
                track->description=line.substr(0,separator);
                track->title=line.substr(separator+3);
            } else track->title=info.live && line.empty() ? channel->description : line;
            track_=std::move(track);
            previous_=line;
        }
        status(wide(info.status)+(info.codec.empty() ? L"" : L" · "+wide(info.codec)));
        return {track_,0,channel->name};
    } catch(const std::exception& e) {
        stop();
        logError(e.what());
        status(L"广播输出失败，正在重试");
        retryAfter_=now+4000;
        return {};
    }
}

void reloadStations() {
    auto catalog=std::make_shared<net::Catalog>(net::readCatalog(state.dir/"self-radio"));
    const std::lock_guard lock(state.mutex);
    state.catalog=catalog;
    state.audioFailed=false;
    state.toast=L"已载入 "+std::to_wstring(catalog->stations.size())+L" 个频道，跳过 "+std::to_wstring(catalog->skipped)+L" 个";
}

void stepStation(int step) {
    auto v=currentSettings();
    if (!v.online) {
        const std::lock_guard lock(state.mutex);
        state.skip=step;
        return;
    }
    const auto* next=state.catalog->select(v.stationId,step);
    if (!next) { showNotification("没有启用的网络频道"); return; }
    v.stationId=next->id;
    applySettings(v);
    showNotification(next->name.c_str());
}

void switchSource() {
    auto v=currentSettings();
    if (v.online) {
        const std::lock_guard lock(state.mutex);
        if (state.library->songs.empty() || v.folder!=state.library->root) {
            state.toast=L"请先扫描本地音乐目录";
            return;
        }
    }
    v.online=!v.online;
    if (v.online) {
        const auto* c=state.catalog->select(v.stationId);
        if (!c) { showNotification("请先启用网络频道"); return; }
        v.stationId=c->id;
    }
    applySettings(v);
    showNotification(v.online ? "自电台 · 网络广播" : "自电台 · 本地音乐");
}
}
