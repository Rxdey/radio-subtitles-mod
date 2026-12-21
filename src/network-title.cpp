#include "network-radio.h"
#include <algorithm>

namespace radio_subtitles::local::net {
namespace {
std::wstring decode(std::string_view bytes,UINT page,DWORD flags=MB_ERR_INVALID_CHARS) {
    if (bytes.empty()) return {};
    std::wstring result(bytes.size(),L'\0');
    const int n=MultiByteToWideChar(page,flags,bytes.data(),static_cast<int>(bytes.size()),
        result.data(),static_cast<int>(result.size()));
    result.resize(n);
    return result;
}

bool han(wchar_t ch) { return ch>=0x3400 && ch<=0x9fff; }

bool broken(std::wstring_view text) {
    return text.empty() || std::any_of(text.begin(),text.end(),[](wchar_t ch){
        return ch==0xfffd || ch<32 || (ch>=127 && ch<=159) || (ch>=0xe000 && ch<=0xf8ff);
    });
}

// 仅在能无损还原原字节且得到有效 UTF-8 时撤销西欧编码误读。
std::wstring repair(std::wstring text) {
    for (UINT page : {1252u,28591u}) {
        BOOL replaced=FALSE;
        std::string raw(text.size(),'\0');
        const int n=WideCharToMultiByte(page,WC_NO_BEST_FIT_CHARS,text.data(),static_cast<int>(text.size()),
            raw.data(),static_cast<int>(raw.size()),nullptr,&replaced);
        if (!n || replaced || decode(raw,page)!=text) continue;
        auto candidate=decode(raw,CP_UTF8);
        if (!broken(candidate) && candidate.size()<text.size()) return candidate;
    }
    return text;
}

// 未声明编码时，GBK 和 Big5 的字节范围重叠。只接受有足够中文证据的候选。
int chineseScore(std::wstring_view text) {
    if (broken(text)) return -1;
    constexpr std::wstring_view common=L"的了一是我你他她它在有不和这這那也来來去爱愛心情人天生月光星夜风風雨海花梦夢想时時間间为為与與无無听聽见見会會让讓能好说說再对對到上下一二三大小多美新世界中国國音乐樂广播廣電电台语語歌声聲曲粤粵华華亚亞洲香港北南东東西张張陈陳王李周林刘劉黃黄邓鄧杨楊";
    int count=0,hits=0;
    for (auto ch:text) {
        if (han(ch)) ++count;
        if (common.find(ch)!=common.npos) ++hits;
    }
    return count>=2 ? count+hits*3 : 0;
}

std::wstring legacy(std::string_view raw) {
    auto gb=decode(raw,936),big=decode(raw,950);
    const int a=chineseScore(gb),b=chineseScore(big);
    if (a>0 || b>0) {
        if (a==b && gb!=big) return {};
        return a>b ? gb : big;
    }
    auto latin=decode(raw,1252);
    // 避免把连续的损坏字节当作一串西欧重音字符。
    const auto high=std::count_if(raw.begin(),raw.end(),[](unsigned char c){return c>=128;});
    return high<=1 || static_cast<size_t>(high)*3<=raw.size() ? latin : std::wstring{};
}
}

std::string decodeIcyTitle(std::string_view raw,std::string_view charset) {
    if (raw.empty() || raw.size()>1024) return {};
    if (raw.starts_with("\xef\xbb\xbf")) raw.remove_prefix(3);
    auto text=decode(raw,CP_UTF8);
    if (text.empty()) {
        if (charset=="gbk" || charset=="gb2312" || charset=="gb18030")
            text=decode(raw,charset=="gb18030"?54936u:936u);
        else if (charset=="big5" || charset=="big-5") text=decode(raw,950);
        else {
            auto partial=decode(raw,CP_UTF8,0);
            // 某些服务器会截断汉字。仅丢弃损坏的括号后缀，不补猜残缺曲名。
            const auto suffix=raw.rfind(" (");
            if (suffix!=raw.npos && raw.ends_with(')') && broken(decode(raw.substr(suffix),CP_UTF8))
                && (charset=="utf-8" || std::any_of(partial.begin(),partial.end(),han))) {
                text=decode(raw.substr(0,suffix),CP_UTF8);
                if (broken(text)) return {};
            } else if (charset=="utf-8" || charset=="utf8" ||
                       std::count_if(partial.begin(),partial.end(),han)>=2) return {};
            else if (charset=="windows-1252" || charset=="iso-8859-1") text=decode(raw,1252);
            else text=legacy(raw);
        }
    }
    if (text.empty()) return {};
    text=repair(std::move(text));
    return broken(text) ? std::string{} : utf8(text);
}
}
