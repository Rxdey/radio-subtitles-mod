using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Collections.Generic;
using System.Web.Script.Serialization;
using System.Runtime.InteropServices;

class Station {
    [ScriptIgnore] public RadioSignal Signal {get;set;}
    public string id { get; set; }
    public string name { get; set; }
    public string url { get; set; }
    public bool enabled { get; set; }
    public string proxy { get; set; }
    public Dictionary<string,string> headers { get; set; }
    public string group { get; set; }
    public string description { get; set; }
    public string source { get; set; }
    public string format { get; set; }
    [ScriptIgnore] public string Kind { get { return String.IsNullOrEmpty(source)?I18n.Text("自定义"):"Radio Browser"; } }
    [ScriptIgnore] public string Summary { get { return String.IsNullOrWhiteSpace(description)?Kind:description; } }
    [ScriptIgnore] public string Badge { get { return String.IsNullOrEmpty(format)?I18n.Text("直播"):format; } }
    [ScriptIgnore] public bool Moving {get;set;}
    [ScriptIgnore] public bool Picked {get;set;}
    [ScriptIgnore] public string GroupLabel { get {return I18n.Group(group)+"  ▾";} }
    [ScriptIgnore] public string LevelLabel {get;set;}
    [ScriptIgnore] public string Hint {get;set;}
    [ScriptIgnore] public bool Local {get;set;}
    [ScriptIgnore] public string Heart { get; set; }
    static readonly string[] colors={"#5A6CD7","#D27753","#248C90","#AE5790","#7560C7","#C49A45","#48739D"};
    [ScriptIgnore] public string TileBrush {
        get {
            uint index=0;
            foreach(var c in Caption) index=unchecked(index*31+c);
            return colors[index%colors.Length];
        }
    }
    [ScriptIgnore] public string Initial { get { return System.Globalization.StringInfo.GetNextTextElement(Caption); } }
    internal Station Clone() {
        var copy=(Station)MemberwiseClone();
        copy.headers=new Dictionary<string,string>(headers);
        return copy;
    }
    [ScriptIgnore] public string Caption { get { return String.IsNullOrWhiteSpace(name) ? I18n.Text("未命名频道") : name; } }
    public Station() {
        enabled=true; proxy="inherit"; headers=new Dictionary<string,string>();
        name=""; url=""; group=Catalog.DEFAULT; description="";source="";format="";
    }
}
class ListFile {
    public int version=1;
    public Dictionary<string,ProxyRule> groupProxies=new Dictionary<string,ProxyRule>();
    public List<string> groups=new List<string>();
    public List<Station> stations=new List<Station>();
}
class ProxyRule {
    public string mode="inherit";
}
class ProxyOptions {
    public bool enabled=false;
    public string mode="system", host="127.0.0.1";
    public int port=7890;
}
class Network {
    public int version=1;
    public ProxyOptions proxy=new ProxyOptions();
    public string discoveryMode="inherit";
    public int connectTimeoutMs=8000, bufferMs=1600;
}
static class Audio {
    [UnmanagedFunctionPointer(CallingConvention.Cdecl,CharSet=CharSet.Unicode)]
    internal delegate int Report(string status,string title,string codec,int playing);
    [DllImport("RadioPreview.dll",CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern int Preview(string input,Report callback,StringBuilder error);
    internal static void Run(string input,Report callback) {
        var error=new StringBuilder(1024);
        if (Preview(input,callback,error)!=0) throw new InvalidDataException(I18n.Audio(error.ToString()));
    }
    internal static string Validate(Station station, Network network,ProxyRule groupProxy=null) {
        var input=new JavaScriptSerializer().Serialize(new {station,network,groupProxy});
        Run(input,null);
        return input;
    }
}
class Catalog {
    internal List<Station> Rows=new List<Station>();
    internal const string DEFAULT="默认分组";
    internal List<string> Groups { get {return user.groups;} }
    internal Network Net;
    internal string Folder;
    readonly JavaScriptSerializer json=new JavaScriptSerializer();
    readonly Dictionary<string,string> originals=new Dictionary<string,string>();
    ListFile user;
    const string USER="stations.json", NETWORK="network.json";

    string Read(string file) {
        var path=Path.Combine(Folder,file);
        if (!File.Exists(path)) return null;
        if (new FileInfo(path).Length>2097152) throw new InvalidDataException(file+I18n.Text(" 超过 2 MB"));
        return File.ReadAllText(path,new UTF8Encoding(false,true));
    }
    T Load<T>(string file) where T:class,new() {
        var data=originals[file]=Read(file);
        if (data==null) return new T();
        var item=json.Deserialize<T>(data);
        if (item==null) throw new InvalidDataException(file+I18n.Text(" 格式无效"));
        return item;
    }
    internal Catalog(string folder) {
        Folder=Path.GetFullPath(folder);
        user=Load<ListFile>(USER);
        Net=Load<Network>(NETWORK);
        // 旧配置保留代理意图，下一次保存时只写入策略，不再写入分组服务器。
        foreach(var rule in user.groupProxies.Values)
            if(rule.mode=="http" || rule.mode=="socks5" || rule.mode=="system") rule.mode="proxy";
        if(originals[NETWORK]!=null) {
            var raw=json.Deserialize<Dictionary<string,object>>(originals[NETWORK]);
            object legacy;
            if(!raw.ContainsKey("discoveryMode") && raw.TryGetValue("discoveryProxy",out legacy))
                Net.discoveryMode=(bool)legacy?"proxy":Net.proxy.enabled?"direct":"inherit";
        }
        if(Net.discoveryMode!="inherit" && Net.discoveryMode!="direct" && Net.discoveryMode!="proxy")
            throw new InvalidDataException(I18n.Text("发现页代理模式无效"));
        if(Net.version!=1 || user.version!=1) throw new InvalidDataException(I18n.Text("配置版本不支持"));
        Rows=user.stations;
        if(!Groups.Contains(DEFAULT)) Groups.Insert(0,DEFAULT);
        foreach(var s in Rows) {
            if(String.IsNullOrWhiteSpace(s.group)) s.group=DEFAULT;
            if(!Groups.Contains(s.group)) Groups.Add(s.group);
        }
        Validate();
    }
    internal Station Match(Station s) {
        return Rows.FirstOrDefault(r=>r.id==s.id || r.url==s.url || (!String.IsNullOrEmpty(s.source) && r.source==s.source));
    }
    internal ProxyRule Route(string name) {
        ProxyRule rule;
        return name!=null && user.groupProxies.TryGetValue(name,out rule)?rule:null;
    }
    internal void SetRoute(string name,ProxyRule rule) {
        if(rule.mode=="inherit") user.groupProxies.Remove(name);
        else user.groupProxies[name]=rule;
    }
    internal void Group(string previous,string next) {
        if(previous==DEFAULT || next=="" || (next!=null && Groups.Contains(next)))
            throw new InvalidDataException(I18n.Text("分组名称不可重复或为空，默认分组不能修改"));
        if(previous==null) Groups.Add(next);
        else {
            var rule=Route(previous);
            user.groupProxies.Remove(previous);
            if(next!=null && rule!=null) SetRoute(next,rule);
            if(next==null) Groups.Remove(previous);
            else Groups[Groups.IndexOf(previous)]=next;
            foreach(var row in Rows.Where(s=>s.group==previous)) row.group=next??DEFAULT;
        }
    }
    void Validate() {
        if (Rows.Count>4096 || Rows.Select(s=>s.id).Distinct().Count()!=Rows.Count)
            throw new InvalidDataException(I18n.Text("频道编号重复或收藏超过 4096 个"));
        var test=new Station{id="check",name="test",url="http://localhost/"};
        Audio.Validate(test,Net);
        foreach(var rule in user.groupProxies.Values) Audio.Validate(test,Net,rule);
        foreach (var s in Rows) {
            try { Audio.Validate(s,Net,Route(s.group)); }
            catch(Exception e) { throw new InvalidDataException(s.Caption+" · "+e.Message,e); }
        }
    }
    // 和游戏分开写入，拒绝静默覆盖工具打开后由游戏更改的文件。
    void Write(string file,string data) {
        string path=Path.Combine(Folder,file);
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            File.WriteAllText(temp,data,new UTF8Encoding(false));
            if (File.Exists(path)) File.Replace(temp,path,path+".bak");
            else File.Move(temp,path);
            originals[file]=data;
        } finally { if(File.Exists(temp)) File.Delete(temp); }
    }
    internal void Save() {
        Validate();
        foreach(var pair in originals)
            if(Read(pair.Key)!=pair.Value) throw new IOException(pair.Key+I18n.Text(" 已被外部修改，请重新打开目录"));
        var stations=json.Serialize(user);
        var network=json.Serialize(Net);
        if(Encoding.UTF8.GetByteCount(stations)>2097152) throw new IOException(I18n.Text("频道列表超过 2 MB"));
        Directory.CreateDirectory(Folder);
        if(originals[NETWORK]!=network) Write(NETWORK,network);
        if(originals[USER]!=stations) Write(USER,stations);
    }
}
