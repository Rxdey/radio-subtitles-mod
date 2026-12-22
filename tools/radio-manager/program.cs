using System;
using System.Linq;
using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Controls;
using System.Diagnostics;

partial class Manager {
    static void Screenshot(FrameworkElement content,string path="manager.png") {
        int width=path=="manager.png"?1260:970;
        int height=path=="manager.png"?800:670;
        content.Measure(new Size(width,height));
        content.Arrange(new Rect(0,0,width,height));
        content.UpdateLayout();
        var bitmap=new RenderTargetBitmap(width,height,96,96,PixelFormats.Pbgra32);
        bitmap.Render(content);
        var encoder=new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using(var output=File.Create(path)) encoder.Save(output);
    }
    static void Require(bool ok,string message) {
        if(!ok) throw new InvalidDataException(message);
    }
    static string Scratch() {
        string dir=Path.Combine(Environment.CurrentDirectory,"test-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(dir);
        return dir;
    }
    static string ConfigFolder(string executableDir) {
        // 按可执行文件的位置确定读写目录，首次启动还没有 JSON 时也使用同一个目录。
        var parent=new DirectoryInfo(executableDir).Parent;
        if(parent!=null) {
            if(String.Equals(parent.Name,"self-radio",StringComparison.OrdinalIgnoreCase)) return parent.FullName;
            var legacy=Path.Combine(parent.FullName,"mods","self-radio");
            if(Directory.Exists(legacy)) return legacy;
        }
        return Path.Combine(executableDir,"self-radio");
    }
    static void CheckConfigFolder() {
        var root=Scratch();
        var data=Path.Combine(root,"mods","self-radio");
        var tool=Directory.CreateDirectory(Path.Combine(data,"RadioManager")).FullName;
        var empty=new Catalog(ConfigFolder(tool+Path.DirectorySeparatorChar));
        Require(empty.Folder==data && empty.Rows.Count==0 && Directory.GetFiles(data).Length==0,"Empty installation");
        empty.Net.bufferMs=2300;
        empty.Rows.Add(new Station{id="saved",name="Demo",url="https://example.org/demo"});
        empty.Save();
        var reopened=new Catalog(ConfigFolder(tool));
        Require(reopened.Net.bufferMs==2300 && reopened.Rows.Single().id=="saved" &&
            File.Exists(Path.Combine(data,"network.json")) && File.Exists(Path.Combine(data,"stations.json")) &&
            !Directory.EnumerateFileSystemEntries(tool).Any(),"Config must stay in parent folder");
        Require(ConfigFolder(Path.Combine(root,"RadioManager"))==data,"Legacy installation");
    }
    static void Check() {
        CheckConfigFolder();
        CheckLegacyRoutes();
        string dir=Scratch();
        var app=new Manager(dir,true);
        Require(app.catalog.Rows.Count==0,"Unexpected presets");
        var demo=new Station{id="demo",name="清晨音乐台",description="中国 · 音乐",source="example",format="MP3",url="http://example.org/one"};
        app.Favorite(demo);
        app.Favorite(demo);
        Require(app.catalog.Rows.Count==1 && app.catalog.Rows[0].group==Catalog.DEFAULT,"Favorite");
        app.GroupForm(null);
        app.Field("GroupName").Text="夜间电台";
        app.SaveGroup();
        string[] titles={"Radio Swiss Jazz","CNR-3 音乐之声","Radio Paradise","AsiaFM 亚洲音乐台","环球资讯","KEXP Seattle"};
        foreach(var title in titles) {
            var row=new Station{id="s"+app.catalog.Rows.Count,name=title,url="http://example.org/"+app.catalog.Rows.Count,
                description="音乐 · 直播",format=app.catalog.Rows.Count%2==0?"HLS":"AAC"};
            app.Favorite(row);
        }
        app.Navigate("Library",Catalog.DEFAULT);
        app.Edit(app.catalog.Rows[0]);
        app.Field("Description").Text="音乐 · 流行";
        app.Field("Headers").Text="Referer: https://example.org/";
        app.Box("Group").SelectedItem="夜间电台";
        app.Box("Override").SelectedIndex=1;
        app.SaveEdit();
        app.Batch(false);
        app.Batch(null);
        Require(app.visible.Count==6 && app.visible.All(s=>s.enabled),"Batch invert");
        app.Field("Query").Text="Jazz";
        app.Batch(false);
        app.Navigate("Library",null);
        app.Options();
        app.Flag("ProxyOn").IsChecked=true;
        app.Box("Mode").SelectedIndex=2;
        app.Box("DiscoveryMode").SelectedIndex=0;
        app.SaveOptions();
        var data=new Catalog(dir);
        Require(RadioDirectory.Route(data.Net)=="proxy","Discovery proxy disabled");
        data.Net.discoveryMode="direct";
        Require(RadioDirectory.Route(data.Net)=="direct","Discovery bypass ignored");
        data.Net.discoveryMode="inherit";
        data.Net.proxy.enabled=false;
        Require(RadioDirectory.Route(data.Net)=="direct","Global bypass ignored");
        Require(data.Net.proxy.mode=="socks5" && data.Net.discoveryMode=="inherit" && data.Rows.Count==7 &&
            data.Rows[0].headers.ContainsKey("Referer") && data.Rows[0].group=="夜间电台" &&
            data.Rows[0].enabled && !data.Rows[1].enabled && data.Rows[2].enabled,"Settings or group lost");
        Screenshot((FrameworkElement)app.window.Content);
        app.Options();
        Screenshot((FrameworkElement)app.window.Content,"settings.png");
        app.Panel("Home");
        CheckInteractions(app,dir);
        CheckLanguage();
        CheckVolumes();
        app.Edit(app.catalog.Rows[0]);
        app.Field("NameField").Text="新频道";
        app.SaveEdit();
        File.AppendAllText(Path.Combine(dir,"stations.json")," ");
        try { app.catalog.Save(); throw new Exception("Stale data overwritten"); }
        catch(IOException e){Trace.WriteLine(e);}
        demo.headers.Add("Authorization","test");
        try { Audio.Validate(demo,data.Net); throw new Exception("Credential header accepted"); }
        catch(InvalidDataException e){Trace.WriteLine(e);}
        File.WriteAllText("check.txt","Verified RadioManager UI, favorites, group isolation, filtered toggles, group proxy, moves, batch deletion, filtered sorting, undo, persistent cache, headers and conflicts");
    }
    static void CheckLanguage() {
        var dir=Scratch();
        File.WriteAllText(Path.Combine(dir,"config.ini"),"[General]\nLanguage=en-US\n");
        I18n.Load(dir);
        var en=new Manager(dir,true);
        Require(en.window.Title=="Self Radio · Radio Manager" && en.Label("Heading").Text=="Favorites","English UI");
        Require(I18n.Audio("播放中")=="Playing" && en.Filter("Language","language")=="","English discovery defaults");
        en.Edit(null);
        Screenshot((FrameworkElement)en.window.Content,"station-en.png");
        Require((string)en.Box("Group").SelectedItem=="Default group","Group display");
        en.Panel("Home");
        Screenshot((FrameworkElement)en.window.Content,"english.png");
        I18n.Switch(dir);
        I18n.Load(dir);
        Require(!I18n.English && en.catalog.Groups.Single()==Catalog.DEFAULT,"Independent language");
    }
    static void CheckLegacyRoutes() {
        string dir=Scratch();
        string stations=Path.Combine(dir,"stations.json");
        File.WriteAllText(stations,"{\"groupProxies\":{\"Jazz\":{\"mode\":\"http\",\"host\":\"old.invalid\",\"port\":9080}}}");
        File.WriteAllText(Path.Combine(dir,"network.json"),"{\"proxy\":{\"enabled\":false},\"discoveryProxy\":false}");
        var data=new Catalog(dir);
        Require(data.Route("Jazz").mode=="proxy" && data.Net.discoveryMode=="inherit","Legacy route conversion");
        data.Save();
        Require(!File.ReadAllText(stations).Contains("old.invalid") && new Catalog(dir).Route("Jazz").mode=="proxy","Legacy endpoint persisted");
    }
    static void CheckProxy(int port) {
        CheckSignals(port);
        var net=new Network {discoveryMode="proxy"};
        net.proxy=new ProxyOptions {mode="http",enabled=false,host="127.0.0.1",port=port};
        try {
            RadioDirectory.Get("stats",net,System.Threading.CancellationToken.None);
            throw new Exception("Unexpected proxy response");
        } catch(IOException e) { Trace.WriteLine(e); }
    }
    static void Probe() {
        System.Threading.SynchronizationContext.SetSynchronizationContext(new System.Windows.Threading.DispatcherSynchronizationContext());
        var manager=new Manager(Scratch(),true);
        var tags=RadioDirectory.Categories("tags",manager.catalog.Net,System.Threading.CancellationToken.None);
        Require(tags.Length>1000,"Incomplete category list");
        manager.Find<Slider>("Volume").Value=0;
        manager.Box("Country").SelectedIndex=1;
        manager.Navigate("Discover",null);
        manager.Field("Query").Text="音乐之声";
        manager.Search();
        var clock=Stopwatch.StartNew();
        long first=-1;
        string result="";
        var timer=new System.Windows.Threading.DispatcherTimer();
        var frame=new System.Windows.Threading.DispatcherFrame();
        timer.Interval=TimeSpan.FromMilliseconds(100);
        bool started=false;
        timer.Tick+=(s,e)=>{
            if(!started && manager.visible.Count>0) {
                var chosen=manager.visible.FirstOrDefault(s1=>s1.format=="HLS")??manager.visible[0];
                Screenshot((FrameworkElement)manager.window.Content);
                manager.Favorite(chosen);
                manager.Start(chosen);
                started=true;
            }
            result=started?manager.Label("Status").Text:manager.Label("Empty").Text;
            if(result.Contains("播放中") && first<0) first=clock.ElapsedMilliseconds;
            if ((started && !manager.previewing) || clock.ElapsedMilliseconds>45000 || (first>=0 && clock.ElapsedMilliseconds-first>13000))
                frame.Continue=false;
        };
        timer.Start();
        System.Windows.Threading.Dispatcher.PushFrame(frame);
        timer.Stop();
        manager.Stop();
        if(first<0 || !result.Contains("播放中")) throw new Exception("Preview failed "+result);
        File.WriteAllText("probe.txt","Verified "+tags.Length+" tags, directory search, favorite and muted XAudio2 preview "+first+" ms "+result);
    }
    [STAThread]
    static int Main(string[] args) {
        bool test=args.Length!=0 && args[0]=="--check",probe=args.Length!=0 && args[0]=="--probe";
        try {
            string folder=ConfigFolder(AppDomain.CurrentDomain.BaseDirectory);
            if(args.Length==2 && args[0]=="--proxy-check") CheckProxy(Int32.Parse(args[1]));
            else if(test) Check();
            else if(probe) Probe();
            else {
                I18n.Load(args.Length>0?args[0]:folder);
                var app=new Application();
                var manager=new Manager(args.Length>0?args[0]:folder);
                app.Run(manager.window);
            }
            return 0;
        } catch(Exception e) {
            Trace.WriteLine(e);
            if(args.Length>0 && args[0]=="--proxy-check") {Console.Error.WriteLine(e);return 1;}
            if(test||probe) File.WriteAllText(test?"check.txt":"probe.txt",e.ToString());
            else MessageBox.Show(e.Message,I18n.Text("自电台 · 加载失败"),MessageBoxButton.OK,MessageBoxImage.Error);
            return 1;
        }
    }
}
