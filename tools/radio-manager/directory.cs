using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Web.Script.Serialization;
using System.Threading;
using System.Diagnostics;
using System.IO;

static class RadioDirectory {
    delegate int Cancel();
    delegate void Reply(IntPtr ptr,int size);
    [DllImport("RadioPreview.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern int BrowseRadio(string request,Cancel cancel,Reply reply,StringBuilder error);

    internal static string Route(Network n) {
        return n.discoveryMode=="inherit" ? (n.proxy.enabled?"proxy":"direct") : n.discoveryMode;
    }
    internal static string Get(string path,Network options,CancellationToken token) {
        Exception failure=null;
        foreach(var node in new[]{"all","de1","fi1"}) {
            token.ThrowIfCancellationRequested();
            try {
                var query=new Station {name="Directory",id="browse",url="https://"+node+".api.radio-browser.info/json/"+path,
                    proxy=Route(options)};
                var request=Audio.Validate(query,options);
                var error=new StringBuilder(1024);
                byte[] data=null;
                int result=BrowseRadio(request,()=>token.IsCancellationRequested?1:0,(ptr,size)=>{
                    data=new byte[size];
                    Marshal.Copy(ptr,data,0,size);
                },error);
                token.ThrowIfCancellationRequested();
                if(result!=0 || data==null) throw new IOException(error.ToString());
                return Encoding.UTF8.GetString(data);
            } catch(IOException e) {Trace.WriteLine(e);failure=e;}
        }
        throw new IOException(I18n.Text("目录连接失败，请检查代理与网络。")+failure.Message,failure);
    }
    class Entry {
        public string name {get;set;}
        public string countrycode {get;set;}
        public string tags {get;set;}
        public string stationuuid {get;set;}
        public string url_resolved {get;set;}
        public string url {get;set;}
        public string codec {get;set;}
        public int bitrate {get;set;}
        public int hls {get;set;}
    }
    internal const int PAGE=30;
    internal static List<Station> Search(string filter,int page,Network network,CancellationToken token,out bool more) {
        string path="stations/search?hidebroken=true&order=clickcount&reverse=true&limit="+(PAGE+1)+"&offset="+(page*PAGE)+filter;
        var entries=new JavaScriptSerializer().Deserialize<List<Entry>>(Get(path,network,token));
        more=entries.Count>PAGE;
        var result=new List<Station>();
        foreach(var row in entries.Take(PAGE)) {
            var url=String.IsNullOrEmpty(row.url_resolved)?row.url:row.url_resolved;
            Uri uri;
            if(!Uri.TryCreate(url,UriKind.Absolute,out uri) || (uri.Scheme!="http" && uri.Scheme!="https") ||
                uri.UserInfo.Length>0 || String.IsNullOrWhiteSpace(row.name) || String.IsNullOrWhiteSpace(row.stationuuid)) continue;
            if(result.Any(s=>s.url==url || s.source==row.stationuuid)) continue;
            var format=row.hls==1?"HLS":(row.codec??"").ToUpperInvariant();
            if(format=="UNKNOWN") format=I18n.Text("直播");
            var tags=String.Join(" · ",(row.tags??"").Split(',').Where(x=>x.Length>0).Take(3));
            var desc=String.Join("   /   ",new[]{row.countrycode,tags,row.bitrate>0?row.bitrate+" kbps":""}.Where(x=>!String.IsNullOrEmpty(x)));
            result.Add(new Station{id="rb-"+row.stationuuid,name=row.name.Trim(),url=url,source=row.stationuuid,
                format=format,description=desc,Heart=I18n.Text("♡  收藏")});
        }
        return result;
    }
    class Category {
        public string name {get;set;}
        public string iso_3166_1 {get;set;}
    }
    internal static string[] Categories(string path,Network network,CancellationToken token) {
        var rows=new JavaScriptSerializer().Deserialize<List<Category>>(Get(path+"?hidebroken=true&order=stationcount&reverse=true&limit=20000",network,token));
        return rows.Where(x=>!String.IsNullOrWhiteSpace(x.name)).Select(x=>
            String.IsNullOrEmpty(x.iso_3166_1)?x.name:x.iso_3166_1+" · "+x.name).Distinct().ToArray();
    }
}
