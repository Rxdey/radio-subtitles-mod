using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Windows;
partial class Manager {
    Station editing;
    string oldGroup;
    static readonly string[] proxyModes={"system","http","socks5"};
    static readonly string[] stationModes={"inherit","direct","proxy"};
    static string[] routeLabels {get{return new[]{I18n.Text("跟随全局"),I18n.Text("直连"),I18n.Text("走代理")};}}
    void GroupForm(string key) {
        oldGroup=key;
        Show("DeleteGroup",key!=null && key!=Catalog.DEFAULT);
        Field("GroupName").Text=I18n.Group(key)??"";
        Field("GroupName").IsReadOnly=key==Catalog.DEFAULT;
        var rule=catalog.Route(key)??new ProxyRule();
        Box("GroupMode").ItemsSource=routeLabels;
        Box("GroupMode").SelectedIndex=Array.IndexOf(stationModes,rule.mode);
        Show("GroupOrder",key!=null && key!=Catalog.DEFAULT);
        groupPosition=catalog.Groups.IndexOf(key);
        GroupStep(0);
        Panel("GroupPanel");
        Field("GroupName").Focus();
    }
    void SaveGroup() {
        var next=oldGroup==Catalog.DEFAULT?Catalog.DEFAULT:Field("GroupName").Text.Trim();
        var rule=new ProxyRule{mode=stationModes[Box("GroupMode").SelectedIndex]};
        Change(()=>{
            if(oldGroup!=next) catalog.Group(oldGroup,next);
            if(oldGroup!=null && oldGroup!=Catalog.DEFAULT) {
                catalog.Groups.Remove(next);
                catalog.Groups.Insert(groupPosition,next);
            }
            catalog.SetRoute(next,rule);
        });
        Navigate("Library",next);
    }
    void DeleteGroup() {
        if(!Confirm(I18n.Text("删除分组「")+group+I18n.Text("」？组内电台会移入默认分组，保留勾选状态。"))) return;
        Change(()=>catalog.Group(group,null));
        Navigate("Library",Catalog.DEFAULT);
    }
    void Options() {
        var n=catalog.Net;
        Flag("ProxyOn").IsChecked=n.proxy.enabled;
        Box("DiscoveryMode").ItemsSource=routeLabels;
        Box("DiscoveryMode").SelectedIndex=Array.IndexOf(stationModes,n.discoveryMode);
        Box("Mode").ItemsSource=new[]{I18n.Text("Windows 系统代理"),"HTTP","SOCKS5"};
        Box("Mode").SelectedIndex=Array.IndexOf(proxyModes,n.proxy.mode);
        Field("Host").Text=n.proxy.host;
        Field("Port").Text=n.proxy.port.ToString();
        Field("Buffer").Text=n.bufferMs.ToString();
        Field("Timeout").Text=n.connectTimeoutMs.ToString();
        Panel("Options");
    }
    void SaveOptions() {
        var n=new Network();
        n.proxy.mode=proxyModes[Box("Mode").SelectedIndex];
        n.proxy.host=n.proxy.mode=="system"?catalog.Net.proxy.host:Field("Host").Text.Trim();
        n.proxy.port=n.proxy.mode=="system"?catalog.Net.proxy.port:Number("Port",1,65535,I18n.Text("端口"));
        if(String.IsNullOrWhiteSpace(n.proxy.host)) throw new InvalidDataException(I18n.Text("请填写代理主机"));
        n.connectTimeoutMs=Number("Timeout",1000,60000,I18n.Text("连接超时"));
        n.bufferMs=Number("Buffer",250,5000,I18n.Text("缓冲时长"));
        n.proxy.enabled=Flag("ProxyOn").IsChecked==true;
        n.discoveryMode=stationModes[Box("DiscoveryMode").SelectedIndex];
        Change(()=>catalog.Net=n);
        Panel("Home");
        if(view=="Discover") RefreshDirectory();
    }
    void Browse() {
        using(var dialog=new System.Windows.Forms.FolderBrowserDialog()){
            dialog.Description=I18n.Text("请选择插件的 mods\\self-radio 目录，或空的测试目录");
            dialog.SelectedPath=catalog.Folder;
            if(dialog.ShowDialog()!=System.Windows.Forms.DialogResult.OK) return;
            Open(dialog.SelectedPath);
        }
    }
    void Edit(Station row) {
        editing=row;
        var s=row??new Station{id="user-"+Guid.NewGuid().ToString("N"),group=group??Catalog.DEFAULT};
        editorId=s.id;
        levelEditing=true;
        levelDirty=false;
        LoadEditorLevel();
        Field("NameField").Text=s.name;
        Field("Description").Text=s.description;
        Field("Url").Text=s.url;
        Field("Headers").Text=String.Join("\r\n",s.headers.Select(h=>h.Key+": "+h.Value));
        Box("Group").ItemsSource=catalog.Groups.Select(I18n.Group).ToArray();
        Box("Group").SelectedIndex=catalog.Groups.IndexOf(s.group);
        Flag("Enabled").IsChecked=s.enabled;
        int selected=Array.IndexOf(stationModes,s.proxy);
        Box("Override").ItemsSource=new[]{I18n.Text("跟随分组"),I18n.Text("直连"),I18n.Text("走代理")};
        Box("Override").SelectedIndex=selected;
        Show("Remove",row!=null);
        Panel("Editor");
        Field("NameField").Focus();
    }
    Station ReadEdit() {
        var row=editing==null?new Station{id=editorId}:editing.Clone();
        row.name=Field("NameField").Text.Trim();
        row.description=Field("Description").Text.Trim();
        row.group=catalog.Groups[Box("Group").SelectedIndex];
        row.enabled=Flag("Enabled").IsChecked==true;
        row.proxy=stationModes[Box("Override").SelectedIndex];
        string url=Field("Url").Text.Trim();
        if(row.url!=url) row.format="";
        row.url=url;
        if(row.name=="" || row.url=="") throw new InvalidDataException(I18n.Text("请填写电台名称和音频地址"));
        ParseHeaders(row,Field("Headers").Text);
        Audio.Validate(row,catalog.Net,catalog.Route(row.group));
        return row;
    }
    void SaveEdit() {
        var row=ReadEdit();
        if(catalog.Rows.Any(x=>x!=editing && x.url==row.url)) throw new InvalidDataException(I18n.Text("此地址已经收藏"));
        // 只调音量时不写回频道及代理文件，也不影响游戏正在使用的目录。
        var serializer=new System.Web.Script.Serialization.JavaScriptSerializer();
        if(editing==null || serializer.Serialize(editing)!=serializer.Serialize(row)) {
            Change(()=>{
                if(editing==null) catalog.Rows.Add(row);
                else catalog.Rows[catalog.Rows.IndexOf(editing)]=row;
            });
            editing=row;
        }
        SaveLevel();
        Panel("Home");
    }
    void Remove() {
        if(!Confirm(I18n.Text("从收藏中移除「")+editing.name+I18n.Text("」？"))) return;
        Change(()=>catalog.Rows.Remove(editing));
        Panel("Home");
    }
    static void ParseHeaders(Station row,string raw) {
        var result=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        foreach(var line in raw.Split('\n')){
            if(String.IsNullOrWhiteSpace(line)) continue;
            int i=line.IndexOf(':');
            if(i<1 || result.ContainsKey(line.Substring(0,i).Trim()))
                throw new InvalidDataException(row.Caption+I18n.Text(" 请按 名称: 值 填写请求头，名称不可重复"));
            result.Add(line.Substring(0,i).Trim(),line.Substring(i+1).Trim());
        }
        row.headers=result;
    }
    int Number(string field,int min,int max,string name) {
        int v;
        if(!Int32.TryParse(Field(field).Text,out v)||v<min||v>max)
            throw new InvalidDataException(name+I18n.Text(" 应在 ")+min+"–"+max+I18n.Text(" 之间"));
        return v;
    }
}
