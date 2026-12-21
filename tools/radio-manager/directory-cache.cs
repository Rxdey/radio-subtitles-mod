using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Diagnostics;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Web.Script.Serialization;

// 只保存公共目录结果。配置、代理、请求头、个人勾选和收藏状态均不进入缓存。
sealed class DirectoryCache {
    internal sealed class Page {
        public DateTime Time {get;set;}
        public bool More {get;set;}
        public List<Station> Rows {get;set;}
    }
    const int LIMIT=64;
    readonly string folder;
    readonly JavaScriptSerializer json=new JavaScriptSerializer();
    readonly Dictionary<string,Page> memory=new Dictionary<string,Page>();
    internal DirectoryCache(string folder) {this.folder=folder;}
    static string Key(string filter,int index) {
        using(var hash=SHA256.Create())
            return BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(index+"|"+filter))).Replace("-","");
    }
    string PathFor(string id) {return Path.Combine(folder,"page-"+id+".json");}
    internal Page Read(string filter,int index) {
        string id=Key(filter,index);
        Page entry;
        try {
            if(!memory.TryGetValue(id,out entry)) {
                var file=new FileInfo(PathFor(id));
                if(!file.Exists || file.Length>2097152) return null;
                entry=json.Deserialize<Page>(File.ReadAllText(file.FullName));
                if(entry==null || entry.Rows==null || entry.Rows.Any(s=>s==null || s.url==null || s.id==null)) return null;
                Remember(id,entry);
            }
            return DateTime.UtcNow-entry.Time<TimeSpan.FromMinutes(30)?entry:null;
        } catch(Exception ex) { Trace.WriteLine(ex);return null; }
    }
    void Remember(string id,Page page) {
        memory[id]=page;
        if(memory.Count>LIMIT) memory.Remove(memory.OrderBy(x=>x.Value.Time).First().Key);
    }
    internal void Save(string filter,int index,List<Station> rows,bool more) {
        var page=new Page {Time=DateTime.UtcNow,Rows=rows,More=more};
        var id=Key(filter,index);
        Remember(id,page);
        try {
            Directory.CreateDirectory(folder);
            File.WriteAllText(PathFor(id),json.Serialize(page),new UTF8Encoding(false));
            foreach(var old in new DirectoryInfo(folder).GetFiles("page-*.json").OrderByDescending(f=>f.LastWriteTimeUtc).Skip(LIMIT))
                old.Delete();
        } catch(Exception ex) { Trace.WriteLine(ex); }
    }
    internal void Clear() {
        memory.Clear();
        if(!Directory.Exists(folder)) return;
        foreach(var path in Directory.GetFiles(folder,"page-*.json")) File.Delete(path);
    }
}
