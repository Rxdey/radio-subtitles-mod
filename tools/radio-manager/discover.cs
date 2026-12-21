using System;
using System.Linq;
using System.Collections.Generic;
using System.Diagnostics;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Controls;

partial class Manager {
    CancellationTokenSource pending;
    int page;
    bool more;
    string searchFilter;
    readonly HashSet<string> populated=new HashSet<string>();
    void InitFilters() {
        Box("Country").ItemsSource=new[]{I18n.Text("全部地区"),I18n.Text("CN · 中国"),I18n.Text("US · 美国"),I18n.Text("GB · 英国"),I18n.Text("JP · 日本"),I18n.Text("HK · 中国香港"),I18n.Text("TW · 中国台湾"),I18n.Text("FR · 法国"),I18n.Text("DE · 德国"),I18n.Text("KR · 韩国")};
        Box("Category").ItemsSource=new[]{I18n.Text("全部分类"),I18n.Text("music · 音乐"),I18n.Text("pop · 流行"),I18n.Text("news · 新闻"),I18n.Text("rock · 摇滚"),I18n.Text("jazz · 爵士"),I18n.Text("classical · 古典"),I18n.Text("dance · 舞曲"),I18n.Text("talk · 谈话"),I18n.Text("oldies · 怀旧"),I18n.Text("electronic · 电子")};
        Box("Language").ItemsSource=new[]{I18n.Text("全部语言"),I18n.Text("chinese · 中文"),I18n.Text("english · 英语"),I18n.Text("japanese · 日语"),I18n.Text("korean · 韩语"),I18n.Text("french · 法语"),I18n.Text("german · 德语"),I18n.Text("spanish · 西班牙语")};
        foreach(var id in new[]{"Country","Category","Language"}) {
            var box=Box(id);
            box.SelectedIndex=0;
            box.DropDownOpened+=(s,e)=>LoadFilters(id);
            box.SelectionChanged+=(s,e)=>{
                if(!loading && view=="Discover" && box.SelectedIndex>=0)
                    window.Dispatcher.BeginInvoke(new Action(()=>{if(checking==null && view=="Discover" && !loading) Search();}));
            };
            box.KeyDown+=(s,e)=>{if(e.Key==System.Windows.Input.Key.Enter) Search();};
        }
        On("Refresh",RefreshDirectory);
        On("ResetSearch",ResetSearch);
        Flag("Supported").Click+=(s,e)=>Fetch(page);
        InitPager();
    }
    async void LoadFilters(string id) {
        if(!populated.Add(id)) return;
        try {
            var net=catalog.Net;
            var path=id=="Country"?"countries":id=="Category"?"tags":"languages";
            var choices=await Task.Run(()=>RadioDirectory.Categories(path,net,CancellationToken.None));
            var box=Box(id);
            var original=box.Items.Cast<string>().ToList();
            var known=new HashSet<string>(original.Select(Head),StringComparer.OrdinalIgnoreCase);
            var keep=box.Text;
            loading=true;
            box.ItemsSource=original.Concat(choices.Where(x=>known.Add(Head(x)))).ToArray();
            box.Text=keep;
            if(original.Contains(keep)) box.SelectedItem=keep;
            box.ToolTip=I18n.Text("已加载 ")+choices.Length+I18n.Text(" 个目录选项");
        } catch(Exception ex) {
            Trace.WriteLine(ex);
            populated.Remove(id);
            Label("Count").Text=I18n.Text("更多分类加载失败，可继续使用常用分类。")+ex.Message;
        } finally {loading=false;}
    }
    static string Head(string text) {return text.Split('·')[0].Trim();}
    string Filter(string id,string key) {
        var text=Box(id).Text.Trim();
        return text.StartsWith(I18n.Text("全部")) || text==""?"":"&"+key+"="+Uri.EscapeDataString(Head(text));
    }
    void CancelSearch() {
        if(pending!=null) {pending.Cancel();pending.Dispose();pending=null;}
    }
    DirectoryCache cache;
    string lastQuery="";
    bool fromCache;
    bool hasResults;
    double discoveryOffset;
    int revision;
    double Offset() {
        var viewer=Viewer(list);
        return viewer==null?0:viewer.VerticalOffset;
    }
    static ScrollViewer Viewer(System.Windows.DependencyObject root) {
        var scroll=root as ScrollViewer;
        if(scroll!=null) return scroll;
        for(int i=0;i<System.Windows.Media.VisualTreeHelper.GetChildrenCount(root);i++) {
            var child=Viewer(System.Windows.Media.VisualTreeHelper.GetChild(root,i));
            if(child!=null) return child;
        }
        return null;
    }
    void ScrollTo(double offset) {
        int mark=++revision;
        window.Dispatcher.BeginInvoke(System.Windows.Threading.DispatcherPriority.Loaded,new Action(()=>{
            if(mark!=revision) return;
            var viewer=Viewer(list);
            if(viewer!=null) viewer.ScrollToVerticalOffset(offset);
        }));
    }
    void ResetSearch() {
        loading=true;
        Field("Query").Clear();
        if(view=="Discover") {
            foreach(var id in new[]{"Country","Category","Language"}) Box(id).SelectedIndex=0;
            Flag("Supported").IsChecked=false;
        }
        loading=false;
        Search();
    }
    void RefreshDirectory() {
        CancelSearch();
        cache.Clear();
        Fetch(page,true,Offset());
    }
    void Search() {
        if(view!="Discover") {LocalRows();return;}
        searchFilter=Filter("Country","countrycode")+Filter("Category","tag")+Filter("Language","language");
        lastQuery=Field("Query").Text.Trim();
        if(lastQuery.Length>0) searchFilter+="&name="+Uri.EscapeDataString(lastQuery);
        lastNonempty=-1;
        Fetch(0);
    }
    void DisplayResults(List<Station> data,bool next,bool cached,double offset) {
        var rows=PageRows(data);
        int unique=rows.Count;
        if(Flag("Supported").IsChecked==true)
            rows.RemoveAll(s=>s.format!="HLS" && s.format!="MP3" && !(s.format??"").StartsWith("AAC"));
        more=next;
        fromCache=cached;
        hasResults=true;
        Bind(rows);
        if(rows.Count>0) lastNonempty=page;
        else if(data.Count==0 && page>0) Label("Empty").Text=I18n.Text("第 ")+(page+1)+I18n.Text(" 页没有结果，请尝试较小的页码。");
        else if(data.Count>0) Label("Empty").Text=unique==0?I18n.Text("本页频道已在上一页显示。"):I18n.Text("本页没有常用格式，试试下一页或取消格式筛选。");
        UpdatePager(true,rows.Count==0);
        ScrollTo(offset);
    }
    async void Fetch(int index,bool force=false,double offset=0) {
        if(index<0 || index>MAX_PAGE_INDEX || checking!=null || view!="Discover") return;
        CancelSearch();
        pending=new CancellationTokenSource();
        var token=pending.Token;
        page=index;
        var net=catalog.Net;
        var filter=searchFilter;
        bool next=false;
        Field("PageInput").Clear();
        UpdatePager(false,false);
        hasResults=false;
        try {
            var hit=force?null:cache.Read(filter,index);
            if(hit!=null) {
                DisplayResults(hit.Rows,hit.More,true,offset);
                return;
            }
            Bind(new List<Station>());
            Label("Empty").Text=force?I18n.Text("已清除列表缓存，正在刷新…"):I18n.Text("正在连接 Radio Browser…");
            var rows=await Task.Run(()=>RadioDirectory.Search(filter,index,net,token,out next));
            if(token.IsCancellationRequested) return;
            cache.Save(filter,index,rows,next);
            DisplayResults(rows,next,false,offset);
        } catch(OperationCanceledException ex) {Trace.WriteLine(ex);}
        catch(Exception ex) {
            Trace.WriteLine(ex);
            if(!token.IsCancellationRequested) Label("Empty").Text=ex.Message+I18n.Text("\n请检查全局设置，点击刷新重试。");
        }
    }
}
