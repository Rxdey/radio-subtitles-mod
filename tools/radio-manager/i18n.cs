using System;
using System.IO;
using System.Diagnostics;
using System.Text.RegularExpressions;
using System.Collections.Generic;

static class I18n {
    static readonly Dictionary<string,string> labels=new Dictionary<string,string>{
        {"当前系统使用 PAC，请改用手动代理","PAC is unsupported. Use a manual proxy."},
        {"请先配置代理服务器","Set up a proxy server first."},
        {"未配置 Windows 手动代理","No Windows manual proxy set."},
        {"频道音量","Station volume"},
        {"跟随全局音量","Use global volume"},
        {"拖动时试听生效，保存后同步至游戏。","Preview changes live. Save to apply in game."},
        {"自电台 · Radio Manager","Self Radio · Radio Manager"},
        {"播放器音量","Preview volume"},
        {"上一台","Previous"},
        {"▶   播放","▶   Play"},
        {"下一台","Next"},
        {"自电台","Self Radio"},
        {"发现电台","Discover"},
        {"全部收藏","Favorites"},
        {"最近播放","Recently played"},
        {"新建分组","New group"},
        {"我的分组","My groups"},
        {"全局设置","Settings"},
        {"＋  添加电台","＋  Add station"},
        {"管理分组","Edit group"},
        {"↻  刷新","↻  Refresh"},
        {"清除全部发现列表缓存，重新加载当前页","Clear discovery cache and refresh this page"},
        {"搜索","Search"},
        {"重置","Reset"},
        {"清空搜索及筛选","Clear search and filters"},
        {"设为切台顺序","Save order"},
        {"保存当前列表顺序，未显示的频道保持原位置","Save this order without moving hidden stations"},
        {"排列当前列表","Sort this list"},
        {"搜索电台","Search stations"},
        {"国家或地区","Country or region"},
        {"选择或输入分类标签","Choose or type a tag"},
        {"选择或输入语言","Choose or type a language"},
        {"仅常用格式","Common formats"},
        {"MP3、AAC、HLS。实际可用性请试听。","MP3, AAC or HLS. Preview to check playback."},
        {"检测连接","Test"},
        {"检测当前列表全部频道，包括停用项。跳过 30 分钟内成功的连接。","Test all listed stations, including disabled ones. Skip successful tests from the last 30 minutes."},
        {"批量管理","Select"},
        {"选择多个电台，移动分组或删除","Select stations to move or delete"},
        {"游戏内","In game"},
        {"全部启用","Enable all"},
        {"全部停用","Disable all"},
        {"反选","Invert"},
        {"移动","Move"},
        {"删除","Delete"},
        {"退出","Exit"},
        {"全选当前","Select all"},
        {"清空","Clear"},
        {"选择或输入分组名称","Choose or type a group"},
        {"取消检测","Cancel test"},
        {"首页","First"},
        {"上一页","Prev"},
        {"下一页","Next"},
        {"跳至","Go to"},
        {"输入页码后按回车","Enter a page number and press Enter"},
        {"跳转","Go"},
        {"撤销","Undo"},
        {"拖动调整切台顺序，或选中频道后按 Alt + ↑ / ↓","Drag to reorder or select and press Alt + ↑ / ↓"},
        {"拖动频道排序","Drag to reorder"},
        {"选择要批量管理的电台","Select for batch actions"},
        {"勾选后在游戏中启用","Enable in game"},
        {"移动到其他分组","Move to group"},
        {"播放此电台","Play station"},
        {"♥  已收藏","♥  Saved"},
        {"电台详情","Station details"},
        {"取消","Cancel"},
        {"保存","Save"},
        {"频道名称","Station name"},
        {"所属分组","Group"},
        {"描述（可选）","Description (optional)"},
        {"音频地址   ·   MP3 / AAC / HLS","Audio URL   ·   MP3 / AAC / HLS"},
        {"频道代理","Station routing"},
        {"游戏内显示","In game"},
        {"加入游戏切台列表","Enable in game"},
        {"请求头（可选）   ·   每行一项，不支持登录凭据","Headers (optional)   ·   One per line. No login credentials."},
        {"▶  试听","▶  Preview"},
        {"移出收藏","Remove favorite"},
        {"网络代理","Proxy"},
        {"发现页连接方式","Discovery routing"},
        {"默认走代理","Use proxy by default"},
        {"关闭后默认直连。分组、频道和发现页仍可选择走代理，共用下方服务器。","When off, connections are direct by default. Groups, stations and discovery can still use the same proxy."},
        {"代理类型","Proxy type"},
        {"主机","Host"},
        {"端口","Port"},
        {"Windows 模式读取系统手动代理。HTTP 和 SOCKS5 使用以上主机与端口。","Windows uses the manual system proxy. HTTP and SOCKS5 use the host and port above."},
        {"连接超时（毫秒）","Connection timeout (ms)"},
        {"音频缓冲（毫秒）","Audio buffer (ms)"},
        {"本地配置","Configuration folder"},
        {"切换目录","Change folder"},
        {"游戏运行中修改配置后，在自电台设置的「网络广播」中重新载入频道配置。","In game, reload stations under Self Radio → Internet Radio to apply changes."},
        {"删除分组","Delete group"},
        {"分组名称","Group name"},
        {"分组用于整理收藏。游戏只播放勾选的频道。","Groups organize favorites. Only checked stations play in game."},
        {"分组代理","Group routing"},
        {"走代理时使用全局设置中的服务器。频道单独指定的连接方式优先。","All routes use the global proxy server. Station overrides take priority."},
        {"↑ 上移分组","↑ Move up"},
        {"↓ 下移分组","↓ Move down"},
        {"跟随全局","Global default"},
        {"直连","Direct"},
        {"走代理","Proxy"},
        {"删除分组「","Delete group “"},
        {"」？组内电台会移入默认分组，保留勾选状态。","”? Stations move to the default group and retain their enabled state."},
        {"Windows 系统代理","Windows proxy"},
        {"请填写代理主机","Enter a proxy host"},
        {"连接超时","Timeout"},
        {"缓冲时长","Buffer"},
        {"请选择插件的 mods\\self-radio 目录，或空的测试目录","Select the plugin's mods\\self-radio folder or an empty test folder"},
        {"跟随分组","Group default"},
        {"请填写电台名称和音频地址","Enter a station name and URL"},
        {"此地址已经收藏","URL already saved"},
        {"从收藏中移除「","Remove “"},
        {" 请按 名称: 值 填写请求头，名称不可重复"," Use unique headers in Name: Value format"},
        {" 应在 "," must be between "},
        {" 之间"," (inclusive)"},
        {"全部地区","All regions"},
        {"CN · 中国","CN · China"},
        {"US · 美国","US · United States"},
        {"GB · 英国","GB · United Kingdom"},
        {"JP · 日本","JP · Japan"},
        {"HK · 中国香港","HK · Hong Kong"},
        {"TW · 中国台湾","TW · Taiwan"},
        {"FR · 法国","FR · France"},
        {"DE · 德国","DE · Germany"},
        {"KR · 韩国","KR · South Korea"},
        {"全部分类","All tags"},
        {"music · 音乐","music"},
        {"pop · 流行","pop"},
        {"news · 新闻","news"},
        {"rock · 摇滚","rock"},
        {"jazz · 爵士","jazz"},
        {"classical · 古典","classical"},
        {"dance · 舞曲","dance"},
        {"talk · 谈话","talk"},
        {"oldies · 怀旧","oldies"},
        {"electronic · 电子","electronic"},
        {"全部语言","All languages"},
        {"chinese · 中文","chinese"},
        {"english · 英语","english"},
        {"japanese · 日语","japanese"},
        {"korean · 韩语","korean"},
        {"french · 法语","french"},
        {"german · 德语","german"},
        {"spanish · 西班牙语","spanish"},
        {"已加载 ","Loaded "},
        {" 个目录选项"," filter options"},
        {"更多分类加载失败，可继续使用常用分类。","Could not load more filters. Common filters are still available."},
        {"全部","All "},
        {"第 ","Page "},
        {" 页没有结果，请尝试较小的页码。"," is empty. Try a lower page number."},
        {"本页频道已在上一页显示。","These stations already appeared on the previous page."},
        {"本页没有常用格式，试试下一页或取消格式筛选。","No common formats here. Try the next page or clear the format filter."},
        {"已清除列表缓存，正在刷新…","Cache cleared. Refreshing…"},
        {"正在连接 Radio Browser…","Connecting to Radio Browser…"},
        {"\n请检查全局设置，点击刷新重试。","\nCheck settings and refresh to retry."},
        {"目录连接失败，请检查代理与网络。","Directory unavailable. Check proxy and network."},
        {"直播","Live"},
        {"♡  收藏","♡  Save"},
        {"拖动左侧六点手柄调整切台顺序，勾选频道在游戏中启用。","Drag the handle to reorder stations. Check a station to enable it in game."},
        {"自电台 · 操作失败","Self Radio · Operation failed"},
        {"Radio Browser   /   试听后点收藏，频道会加入默认分组并在游戏中启用","Radio Browser   /   Save stations to the default group and enable them in game."},
        {"本次打开后播放过的频道，试听不会自动加入收藏。","Played this session. Previewing does not add favorites."},
        {"编辑","Edit"},
        {"编辑频道","Edit station"},
        {"取消收藏","Remove favorite"},
        {"收藏到默认分组","Save to default group"},
        {"没有匹配的频道，试试其他分类或关键词","No matches. Try another tag or keyword."},
        {"还没有播放记录","No recent stations"},
        {"收藏夹还是空的\n从「发现电台」收藏直播，或在右上角添加自定义电台。","No favorites yet\nSave a station in Discover or add a custom station above."},
        {"没有匹配的电台","No matching stations"},
        {"当前 {0} 个频道    ·    已勾选 {1}    ·    游戏共启用 {2} 个","{0} listed    ·    {1} checked    ·    {2} enabled in game"},
        {"当前 ","Showing "},
        {" 个频道"," stations"},
        {"   ·   已缓存","   ·   Cached"},
        {"已收藏到默认分组，并在游戏中启用","Saved to default group and enabled in game"},
        {"自电台 · 加载失败","Self Radio · Load failed"},
        {"请输入有效的正整数页码","Enter a positive page number"},
        {" 页"," "},
        {"返回第 ","Back to page "},
        {"点击检测音频连接 · ","Test audio connection · "},
        {"等待音频超时（","Audio timeout ("},
        {" 秒）"," s)"},
        {"快速","Fast"},
        {"一般","Fair"},
        {"较慢","Slow"},
        {" · 音频首帧 "," · First audio frame "},
        {"检测失败 · ","Test failed · "},
        {" · 点击重新检测"," · Click to retest"},
        {"选择一个电台","Select a station"},
        {"准备就绪   ·   播放音量独立于游戏","Ready   ·   Preview volume is separate from game volume"},
        {"■   停止","■   Stop"},
        {"正在连接…","Connecting…"},
        {"已将「","Moved “"},
        {"」移至当前列表第 ","” to position "},
        {" 位"," "},
        {"已撤销","Undone"},
        {"位置 ","Position "},
        {"批量管理  /  勾选频道后可移动或删除。选择目标分组也可直接输入新名称。","Select stations to move or delete. Type a name to create a group."},
        {"已选 ","Selected "},
        {"，移至",", move to"},
        {"包含 ","Includes "},
        {" 个当前筛选未显示的频道，移动或删除时会一起处理。"," hidden stations. Changes apply to these too."},
        {" 个频道，勾选仅用于本次批量操作。"," stations. Selection is for batch actions only."},
        {"请选择目标分组或输入新名称","Choose a group or enter a new name"},
        {"选择的频道都在这个分组中","All selected stations are already in this group"},
        {"已将 ","Moved "},
        {" 个频道移至「"," stations to “"},
        {"已取消收藏「","Removed “"},
        {"系统设置","System settings"},
        {"全局代理 · ","Global proxy · "},
        {"正在取消检测…","Canceling…"},
        {"正在等待音频首帧 · ","Waiting for audio · "},
        {"检测中   ","Testing   "},
        {"    ·    失败 ","    ·    Failed "},
        {"当前没有可检测的频道","No stations to test"},
        {"全部连接已在 30 分钟内检测成功，点击信号图标可重新检测","All passed within 30 minutes. Click a signal icon to retest."},
        {"检测中   0 / ","Testing   0 / "},
        {"已取消","Canceled"},
        {"检测完成","Test complete"},
        {"    ·    成功 ","    ·    Passed "},
        {"    ·    缓存 ","    ·    Cached "},
        {"自定义","Custom"},
        {"未命名频道","Untitled station"},
        {"默认分组","Default group"},
        {" 超过 2 MB"," exceeds 2 MB"},
        {" 格式无效"," is invalid"},
        {"发现页代理模式无效","Invalid discovery route"},
        {"配置版本不支持","Unsupported configuration version"},
        {"分组名称不可重复或为空，默认分组不能修改","Group names must be unique and nonempty. The default group is protected."},
        {"频道编号重复或收藏超过 4096 个","Duplicate station ID or more than 4096 favorites"},
        {" 已被外部修改，请重新打开目录"," changed externally. Reopen the folder."},
        {"频道列表超过 2 MB","Station list exceeds 2 MB"},
        {"切台顺序","Play order"},
        {"名称 A → Z","Name A → Z"},
        {"名称 Z → A","Name Z → A"},
        {"按分组","Group"},
        {"已启用优先","Enabled first"},
        {"倒序","Reverse"},
        {"当前仅调整浏览顺序，选择「切台顺序」可手动拖动。","Display order only. Choose Play order to drag stations."},
        {"已保存当前 ","Saved order for "},
        {" 个频道的切台顺序"," stations"},
        {" 等"," and others"},
        {"\n包含当前筛选未显示的 ","\nIncludes "},
        {" 个频道。"," hidden stations."},
        {"从收藏删除这 ","Remove "},
        {" 个频道？\n"," favorites?\n"},
        {"\n分组和其他频道将保留。","\nGroups and other stations will be kept."},
        {"已删除 ","Removed "},
        {" 个收藏频道"," favorites"},
        {"」？","”?"},
        {"」","”"}
    };
    internal static bool English {get; private set;}
    internal static string Text(string key) {
        string value;
        return English && key!=null && labels.TryGetValue(key,out value)?value:key;
    }
    // 只翻译静态属性，用户输入的频道、歌曲和分组名称保持原样。
    internal static string Markup(string markup) {
        return English?Regex.Replace(markup,"=\"([^\"]*)\"",m=>"=\""+Text(m.Groups[1].Value)+"\""):markup;
    }
    internal static string Group(string name) {
        return name==Catalog.DEFAULT?Text(name):name;
    }
    internal static string Audio(string message) {
        if(!English || message==null) return message;
        if(message.StartsWith("缓冲中",StringComparison.Ordinal)) return "Buffering"+message.Substring(3);
        if(message.StartsWith("播放中",StringComparison.Ordinal)) return "Playing"+message.Substring(3);
        if(message.StartsWith("重新连接中",StringComparison.Ordinal)) return "Reconnecting"+message.Substring(5);
        if(message.StartsWith("正在连接",StringComparison.Ordinal)) return "Connecting"+message.Substring(4);
        if(message.StartsWith("等待重连 · ",StringComparison.Ordinal)) return "Retrying · "+message.Substring(7);
        if(message.StartsWith("连接失败 · ",StringComparison.Ordinal)) return "Connection failed · "+message.Substring(7);
        if(message.StartsWith("音频服务错误 · ",StringComparison.Ordinal)) return "Audio error · "+message.Substring(9);
        if(message.StartsWith("重新缓冲中",StringComparison.Ordinal)) return "Rebuffering"+message.Substring(5);
        return Text(message);
    }
    const string FILE_NAME="manager-language.txt";
    internal static void Load(string folder) {
        English=false;
        try {
            var path=Path.Combine(folder,FILE_NAME);
            if(File.Exists(path)) {
                English=String.Equals(File.ReadAllText(path).Trim(),"en-US",StringComparison.OrdinalIgnoreCase);
                return;
            }
            // 首次使用跟随插件设置，以后单独保存。
            var ini=Path.Combine(folder,"config.ini");
            if(File.Exists(ini)) {
                bool general=false;
                foreach(var line in File.ReadLines(ini)) {
                    var value=line.Trim();
                    if(value.StartsWith("[")) general=String.Equals(value,"[General]",StringComparison.OrdinalIgnoreCase);
                    if(general && Regex.IsMatch(value,@"^Language\s*=\s*en-US$",RegexOptions.IgnoreCase)) English=true;
                }
            }
        } catch(Exception ex) {Trace.WriteLine(ex);}
    }
    internal static void Switch(string folder) {
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder,FILE_NAME),English?"zh-CN":"en-US");
        English=!English;
    }
}
