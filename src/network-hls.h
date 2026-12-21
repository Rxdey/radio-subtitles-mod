#pragma once
#include "network-decoder.h"
namespace radio_subtitles::local::net {
std::string fetch(const Station&, const Options&, Sink&, std::string& url, size_t limit);
void livePlaylist(const Station&,const Options&,Sink&,std::string url,std::string list);
}
