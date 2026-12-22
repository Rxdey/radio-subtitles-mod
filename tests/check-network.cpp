#include "network-radio.h"
#include "station-volumes.h"
#include "radio-controls.h"
#include <fstream>
#include <iostream>
#include <cmath>

using namespace radio_subtitles::local;
extern "C" void logLine(const char* msg){std::cerr<<msg<<'\n';}
void verify(bool value,const char* msg){if (!value) throw std::runtime_error(msg);}

void checkTitles() {
    using net::decodeIcyTitle;
    verify(decodeIcyTitle("陈奕迅 - 富士山下")=="陈奕迅 - 富士山下","UTF-8 title");
    verify(decodeIcyTitle(utf8(wide("音乐台",1252)))=="音乐台","Double encoded UTF-8");
    verify(decodeIcyTitle("Beyonc\xe9")=="Beyoncé","Western accent");
    verify(decodeIcyTitle("\xd6\xd0\xb9\xfa\xd2\xf4\xc0\xd6")=="中国音乐","GBK title");
    verify(decodeIcyTitle("\xa4\xa4\xb0\xea\xad\xb5\xbc\xd6")=="中國音樂","Big5 title");
    verify(decodeIcyTitle("\xa4\xa4","big5")=="中","Declared Big5");
    verify(decodeIcyTitle("\xd6\xd0","gbk")=="中","Declared GBK");
    verify(decodeIcyTitle("歌手 - 歌名 (AsiaFM亚洲粤语\xe5\x8f?)")=="歌手 - 歌名","Damaged ICY suffix");
    verify(decodeIcyTitle("邓丽\xe6\xac?- \xe5\x88 (AsiaFM亚洲粤语\xe5\x8f?)").empty(),"Damaged AsiaFM title");
    verify(decodeIcyTitle("\xff\xff\xff").empty(),"Invalid ICY bytes");
}

void checkList() {
    checkTitles();
    MenuButton back;
    verify(stationCommand(VK_RETURN)==StationCommand::Tune && stationCommand(VK_GAMEPAD_A)==StationCommand::Tune,"A/Enter must tune");
    verify(stationCommand('R')==StationCommand::Reset && stationCommand(VK_GAMEPAD_X)==StationCommand::Reset,"R/X restore");
    verify(stationCommand(VK_LEFT)==StationCommand::Lower && stationCommand(VK_GAMEPAD_DPAD_LEFT)==StationCommand::Lower &&
        stationCommand(VK_RIGHT)==StationCommand::Raise && stationCommand(VK_GAMEPAD_DPAD_RIGHT)==StationCommand::Raise,"Channel volume arrows");
    verify(stationCommand(VK_DOWN)==StationCommand::None && stationCommand('R'|0x200)==StationCommand::None,"Ignore navigation and modified R");
    verify(back.poll(true,false,100) && !back.poll(true,true,120) && !back.poll(false,true,150),"Duplicate B navigation");
    verify(back.poll(true,true,210) && !back.poll(true,false,380) && !back.poll(false,false,400),"Held B");
    verify(back.poll(false,true,600) && !back.poll(true,false,615),"ViceHook B fallback");
    RadioKeys keys;
    verify(keys.poll(false,0,255,false)==RadioKeys::None && keys.poll(true,0,255,false)==RadioKeys::None &&
           keys.poll(true,0,255,false)==RadioKeys::None,"Held throttle");
    keys.poll(true,0,0,false);
    verify(keys.poll(true,0,180,false)==RadioKeys::Next && keys.poll(true,0,180,false)==RadioKeys::None,"Trigger edge");
    keys.poll(true,0,0,false);
    verify(keys.poll(true,200,0,false)==RadioKeys::Previous && keys.poll(true,0,0,true)==RadioKeys::Switch,"Source controls");
    const fs::path dir="network-fixture";
    fs::create_directories(dir);
    const auto file=dir/"station-volumes.json";
    fs::remove(file);
    verify(net::stationVolume(net::readVolumes(dir),"a",80)==80,"Default volume");
    net::saveVolume(dir,"a",0);
    net::saveVolume(dir,"c",200);
    const auto levels=net::readVolumes(dir);
    verify(net::stationVolume(levels,"a",80)==0 && net::stationVolume(levels,"c",30)==200,"Absolute station volume");
    // 同一输入电平依次切换静音、放大和跟随，验证真实混音块。
    for (const auto& [id,expected]:std::array{std::pair{"a",0.f},std::pair{"c",.4f},std::pair{"other",.16f}}) {
        MixerBlock block{};
        block.valid=1;
        block.left[0]=.2f;
        block.right[0]=-.2f;
        block.applyVolume(net::stationVolume(levels,id,80));
        verify(std::abs(block.left[0]-expected)<.00001f && std::abs(block.right[0]+expected)<.00001f,
            "Stereo station volume");
    }
    net::saveVolume(dir,"a",net::FOLLOW_GLOBAL);
    verify(net::stationVolume(net::readVolumes(dir),"a",105)==105 && net::readVolumes(dir).at("c")==200,"Reset only one station");
    std::ofstream(file)<<R"({"a":201})";
    bool rejected=false;
    try { net::saveVolume(dir,"c",90); }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; rejected=true; }
    verify(rejected,"Do not overwrite invalid volume files");
    fs::remove(file);
    std::ofstream(dir/"network.json")<<R"({"proxy":{"enabled":false,"mode":"http","host":"127.0.0.1","port":8118}})";
    std::ofstream(dir/"stations.json")<<R"({"groupProxies":{"Jazz":{"mode":"socks5","host":"127.0.0.2","port":1088}},"stations":[
        {"id":"bad","name":"Bad","url":"file:///x"},
        {"id":"c","name":"Custom","group":"Jazz","url":"https://example.org/list","headers":{"X-Test":"ok"}},
        {"id":"b","name":"B","enabled":false,"url":"https://example.org/mp3"},
        {"id":"a","name":"Demo","url":"http://localhost/live?channel=1"}]})";
    auto c=net::readCatalog(dir);
    verify(c.skipped==1 && c.stations.size()==2 && c.select("")->id=="c","Catalog parse");
    verify(c.select("c")->resolved.mode=="http" && c.select("c")->resolved.port==8118 &&
           c.select("c")->resolved.host=="127.0.0.1" && c.select("c")->proxy=="proxy","Group route");
    auto [forced,options]=net::parsePreview(R"({"station":{"id":"x","name":"test","proxy":"direct","url":"https://example.org"},"network":{"proxy":{"enabled":true,"mode":"http","port":8118}},"groupProxy":{"mode":"socks5","port":1088}})");
    verify(forced.proxy=="direct" && options.port==8118,"Station override");
    auto [inherited,via]=net::parsePreview(R"({"station":{"id":"x","name":"test","url":"https://example.org"},"network":{"bufferMs":2200,"proxy":{"mode":"http","port":8080}},"groupProxy":{"mode":"proxy"}})");
    verify(inherited.proxy=="proxy" && via.mode=="http" && via.port==8080 && via.buffer==2200,"Group preview");
    auto [explicitProxy,endpoint]=net::parsePreview(R"({"station":{"id":"x","name":"test","proxy":"proxy","url":"https://example.org"},"network":{"proxy":{"enabled":false,"mode":"http","port":8089}},"groupProxy":{"mode":"direct"}})");
    verify(explicitProxy.proxy=="proxy" && endpoint.port==8089 && !endpoint.enabled,"Channel overrides direct group");
    verify(c.select("c",1)->id=="a" && c.select("a",-1)->id=="c","Skip disabled stations");
    verify(c.select("missing",1)->id=="a" && c.select("b",1)->id=="a","Step from fallback station");
    std::ofstream(dir/"stations.json")<<R"({"stations":[{"id":"a","enabled":false}]})";
    verify(!net::readCatalog(dir).select(""),"Empty list");
}

int main(int argc,char** argv) try {
    if (argc==1) { checkList();std::cout<<"Verified network catalog, validation, sorting and station switches\n";return 0;}
    net::Station s;
    s.url=argv[1];
    net::Options o;
    o.buffer=350;
    if (argc>2) {
        std::ifstream file(argv[2]);
        std::string request((std::istreambuf_iterator<char>(file)),{});
        std::tie(s,o)=net::parsePreview(request);
    }
    const bool fixture=std::string_view(argv[1])=="--fixture";
    net::LiveStream stream(s,o,fixture);
    unsigned blocks=0;
    float peak=0;
    auto end=GetTickCount64()+18000;
    for (unsigned i=0;GetTickCount64()<end;++i) {
        MixerBlock block{};
        if (stream.pull(i,block)) {
            MixerBlock again{};
            verify(stream.pull(i,again) && again.left==block.left,"Tick replay failed");
            for (auto v:block.left) peak=std::max(peak,std::abs(v));
            if (++blocks>=200 && (fixture || peak>0.0001f)) break;
        }
        if (stream.info().status.find("失败")!=std::string::npos) break;
        Sleep(5);
    }
    auto info=stream.info();
    std::cout<<info.status<<" codec="<<info.codec<<" blocks="<<blocks<<" peak="<<peak<<" title="<<info.title<<'\n';
    if (fixture) verify(blocks>=200 && info.title=="Demo - Track" && info.attempt==1,"Proxy/ICY/retry failed");
    else verify(blocks>=200 && peak>0.0001f,"No decoded broadcast");
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
