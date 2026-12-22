using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Reflection;
using System.Diagnostics;
using System.Threading;

partial class Manager {
    static string LIBRARY_HINT {get{return I18n.Text("拖动左侧六点手柄调整切台顺序，勾选频道在游戏中启用。");}}
    Window window;
    Catalog catalog;
    ListBox list;
    bool loading;
    string view="Library",group;
    List<Station> visible=new List<Station>(),history=new List<Station>();
    T Find<T>(string name) where T:class {return (T)window.FindName(name);}
    TextBox Field(string name) {return Find<TextBox>(name);}
    TextBlock Label(string name) {return Find<TextBlock>(name);}
    ComboBox Box(string name) {return Find<ComboBox>(name);}
    Button Btn(string name) {return Find<Button>(name);}
    CheckBox Flag(string name) {return Find<CheckBox>(name);}
    void Show(string name,bool yes) {Find<FrameworkElement>(name).Visibility=yes?Visibility.Visible:Visibility.Collapsed;}
    void Run(Action action) {
        try {action();} catch(Exception ex){Error(ex);}
    }
    void On(string name,Action action) {Btn(name).Click+=(s,e)=>Run(action);}
    void Error(Exception ex) {
        Trace.WriteLine(ex);
        MessageBox.Show(window,ex.Message,I18n.Text("自电台 · 操作失败"),MessageBoxButton.OK,MessageBoxImage.Warning);
    }
    bool Confirm(string text) {
        return MessageBox.Show(window,text,I18n.Text("自电台"),MessageBoxButton.YesNo,MessageBoxImage.Question,MessageBoxResult.No)==MessageBoxResult.Yes;
    }
    Manager(string folder,bool isolated=false) {
        cache=new DirectoryCache(isolated?Path.Combine(folder,"test-cache"):
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"RadioSubtitles","Discovery"));
        using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("window.xaml"))
            using(var reader=new StreamReader(stream))
                window=(Window)System.Windows.Markup.XamlReader.Parse(I18n.Markup(reader.ReadToEnd()));
        On("SwitchLanguage",SwitchLanguage);
        // 默认按可用工作区缩放，保留任务栏和标题栏。
        var area=SystemParameters.WorkArea;
        window.MinWidth=Math.Min(980,area.Width);
        window.MinHeight=Math.Min(600,area.Height);
        window.Width=Math.Min(1480,Math.Round(area.Width*.88));
        window.Height=Math.Min(1040,Math.Round(area.Height*.91));
        list=Find<ListBox>("Stations");
        list.AddHandler(Button.ClickEvent,new RoutedEventHandler((s,e)=>Run(()=>RowAction(e.OriginalSource as FrameworkElement))));
        list.MouseDoubleClick+=(s,e)=>{
            var target=e.OriginalSource as TextBlock;
            if(checking==null && target!=null && target.DataContext is Station) Run(()=>Start((Station)target.DataContext));
        };
        Field("Query").KeyDown+=(s,e)=>{if(e.Key==Key.Enter) Run(Search);};
        Field("Query").TextChanged+=(s,e)=>{if(!loading && view!="Discover") LocalRows();};
        On("Search",Search);
        On("Library",()=>Navigate("Library",null));
        On("History",()=>Navigate("History",null));
        On("Discover",()=>Navigate("Discover",null));
        On("All",()=>Batch(true));
        On("None",()=>Batch(false));
        On("Invert",()=>Batch(null));
        On("NewGroup",()=>GroupForm(null));
        On("Rename",()=>GroupForm(group));
        On("DeleteGroup",DeleteGroup);
        On("GroupPanelSave",SaveGroup);
        On("Add",()=>Edit(null));
        On("Settings",Options);
        On("Browse",Browse);
        On("OptionsSave",SaveOptions);
        On("EditorSave",SaveEdit);
        On("Remove",Remove);
        On("Test",()=>Start(ReadEdit(),true));
        InitChecks();
        SetupDrag();
        foreach(var id in new[]{"GroupPanel","Editor","Options"}) On(id+"Cancel",()=>Panel("Home"));
        On("Play",Toggle);
        On("Prev",()=>Step(-1));
        On("Next",()=>Step(1));
        InitVolumes(isolated);
        window.Closing+=(s,e)=>{CancelSearch();Stop();};
        Box("Mode").SelectionChanged+=(s,e)=>Find<Grid>("ProxyEndpoint").IsEnabled=Box("Mode").SelectedIndex>0;
        SetupOrder();
        InitActions();
        InitFilters();
        Open(folder);
    }
    // 在主列表切换，避免重建窗口时丢失未保存的表单。
    void SwitchLanguage() {
        if(checking!=null || moving) return;
        var folder=catalog.Folder;
        I18n.Switch(folder);
        try {
            var next=new Manager(folder);
            next.history.AddRange(history);
            next.Find<Slider>("Volume").Value=Find<Slider>("Volume").Value;
            next.window.WindowStartupLocation=WindowStartupLocation.Manual;
            next.window.Width=window.Width;
            next.window.Height=window.Height;
            next.window.Top=window.Top;
            next.window.Left=window.Left;
            next.window.WindowState=window.WindowState;
            if(view!="Library" || group!=null) next.Navigate(view,group);
            next.window.Show();
            Application.Current.MainWindow=next.window;
        } catch(Exception ex) {
            Trace.WriteLine(ex);
            I18n.Switch(folder);
            throw;
        }
        window.Close();
    }
    void Open(string folder) {
        var data=new Catalog(folder);
        Stop();
        playing=null;
        history.Clear();
        catalog=data;
        levels.Clear();
        globalVolume=80;
        RefreshVolumes(true);
        Label("Folder").ToolTip=Label("Folder").Text=data.Folder;
        Idle();
        Navigate("Library",null);
    }
    static void Highlight(Button button,bool selected) {
        button.Foreground=new SolidColorBrush(selected?Color.FromRgb(84,67,192):Color.FromRgb(77,80,105));
        button.Background=selected?new SolidColorBrush(Color.FromRgb(237,234,255)):Brushes.Transparent;
        button.FontWeight=selected?FontWeights.SemiBold:FontWeights.Normal;
    }
    void Panel(string panel) {
        if(panel!="Editor" && levelEditing) {
            levelEditing=false;
            levelDirty=false;
            UpdatePreviewVolume();
        }
        Btn("SwitchLanguage").IsEnabled=panel=="Home";
        if(panel!="Home") EndMove(true);
        foreach(var key in new[]{"Home","Options","Editor","GroupPanel"}) Show(key,key==panel);
        foreach(var id in new[]{"Discover","Library","History","Settings"})
            Highlight(Btn(id),panel=="Options"?id=="Settings":id==view && group==null);
        Groups();
    }
    void Navigate(string page,string selected) {
        if(view=="Discover" && hasResults) discoveryOffset=Offset();
        EndMove(false);
        Notice(null,null);
        CancelSearch();
        group=selected;
        view=page;
        loading=true;
        Field("Query").Text=view=="Discover"?lastQuery:"";
        loading=false;
        Panel("Home");
        bool discovery=view=="Discover",library=view=="Library";
        Label("Heading").Text=I18n.Group(selected)??(discovery?I18n.Text("发现电台"):library?I18n.Text("全部收藏"):I18n.Text("最近播放"));
        Label("Sub").Text=discovery?I18n.Text("Radio Browser   /   试听后点收藏，频道会加入默认分组并在游戏中启用"):
            library?LIBRARY_HINT:I18n.Text("本次打开后播放过的频道，试听不会自动加入收藏。");
        Show("Refresh",discovery);
        Show("Filters",discovery);
        Show("Pages",discovery);
        Show("ReturnPage",false);
        Show("Batch",library);
        Show("Rename",selected!=null);
        UpdateSort();
        if(discovery && searchFilter!=null) Fetch(this.page,false,discoveryOffset);
        else Search();
    }
    void Groups() {
        var host=Find<StackPanel>("Groups");
        host.Children.Clear();
        foreach(var key in catalog.Groups) {
            var button=new Button {Style=(Style)window.FindResource("Nav"),ToolTip=I18n.Group(key)};
            int size=catalog.Rows.Count(r=>r.group==key);
            var rule=catalog.Route(key);
            if(rule!=null) button.ToolTip=I18n.Group(key)+" · "+RouteLabel(rule.mode,null,catalog.Net.proxy);
            var line=new DockPanel{Width=144};
            var count=new TextBlock{Text=size.ToString(),Foreground=Brushes.SlateGray,FontSize=12};
            DockPanel.SetDock(count,Dock.Right);
            line.Children.Add(count);
            line.Children.Add(new TextBlock{Text=I18n.Group(key),TextTrimming=TextTrimming.CharacterEllipsis,Margin=new Thickness(0,0,6,0)});
            button.Content=line;
            Highlight(button,group==key && Find<DockPanel>("Options").Visibility!=Visibility.Visible);
            button.Click+=(s,e)=>Run(()=>Navigate("Library",key));
            host.Children.Add(button);
        }
    }
    void LocalRows() {
        var rows=view=="History"?history:catalog.Rows;
        string term=Field("Query").Text.Trim();
        Bind(Sorted(rows.Where(s=>(group==null||s.group==group) &&
            (s.name+" "+s.description).IndexOf(term,StringComparison.OrdinalIgnoreCase)>=0)).ToList());
    }
    void Bind(List<Station> rows) {
        Notice(null,null);
        visible=rows;
        UpdateSort();
        bool local=view=="Library";
        foreach(var s in rows) {
            SetBadge(s);
            s.Signal=SignalFor(s);
            s.Local=local;
            s.Moving=moving && local;
            s.Picked=picked.Contains(s.id);
            s.Heart=local?I18n.Text("编辑"):catalog.Match(s)==null?I18n.Text("♡  收藏"):I18n.Text("♥  已收藏");
            s.Hint=local?I18n.Text("编辑频道"):s.Heart.StartsWith("♥")?I18n.Text("取消收藏"):I18n.Text("收藏到默认分组");
        }
        var previous=list.SelectedItem as Station;
        list.ItemsSource=null;
        list.ItemsSource=rows;
        if(previous!=null && rows.Contains(previous)) {list.SelectedItem=previous;list.ScrollIntoView(previous);}
        Label("Empty").Text=rows.Count>0?"":view=="Discover"?I18n.Text("没有匹配的频道，试试其他分类或关键词"):
            view=="History"?I18n.Text("还没有播放记录"):catalog.Rows.Count==0?I18n.Text("收藏夹还是空的\n从「发现电台」收藏直播，或在右上角添加自定义电台。"):I18n.Text("没有匹配的电台");
        Label("Count").Text=local?String.Format(I18n.Text("当前 {0} 个频道    ·    已勾选 {1}    ·    游戏共启用 {2} 个"),rows.Count,rows.Count(s=>s.enabled),catalog.Rows.Count(s=>s.enabled)):
            I18n.Text("当前 ")+rows.Count+I18n.Text(" 个频道")+(view=="Discover" && hasResults && fromCache?I18n.Text("   ·   已缓存"):"");
        if(moving) MoveSummary();

    }
    void RowAction(FrameworkElement element) {
        if(element==null || checking!=null) return;
        var row=element.DataContext as Station;
        if(row==null) return;
        list.SelectedItem=row;
        if((string)element.Tag=="signal") {CheckStations(row);return;}
        if((string)element.Tag=="move") {BeginMove(row);return;}
        if((string)element.Tag=="pick") {
            if(!picked.Add(row.id)) picked.Remove(row.id);
            UpdatePicks();
            return;
        }
        if(element is CheckBox) {
            Change(()=>row.enabled=!row.enabled);
            return;
        }
        if((string)element.Tag=="play") {Start(row);return;}
        if((string)element.Tag!="fav") return;
        if(view=="Library") {Edit(row);return;}
        var saved=catalog.Match(row);
        if(saved!=null) {Unfavorite(saved);return;}
        Favorite(row);
    }
    void Favorite(Station row) {
        if(catalog.Match(row)!=null) return;
        var saved=row.Clone();
        saved.group=Catalog.DEFAULT;
        saved.enabled=true;
        Change(()=>catalog.Rows.Add(saved));
        Notice(I18n.Text("已收藏到默认分组，并在游戏中启用"),()=>catalog.Rows.Remove(saved));
    }
    void Batch(bool? enabled) {
        if(visible.Count==0) return;
        var before=visible.ToDictionary(s=>s,s=>s.enabled);
        Change(()=>{foreach(var s in visible) s.enabled=enabled??!s.enabled;});
        Notice(Label("Count").Text,()=>{foreach(var pair in before) pair.Key.enabled=pair.Value;});
    }
    void Change(Action change) {
        var offset=Offset();
        try {
            change();
            catalog.Save();
        } catch(Exception ex) {
            Trace.WriteLine(ex);
            catalog=new Catalog(catalog.Folder);
            if(group!=null && !catalog.Groups.Contains(group)) group=null;
            if(view=="Discover") Bind(visible); else LocalRows();
            Groups();
            throw;
        }
        Groups();
        if(view=="Discover") Bind(visible); else LocalRows();
        ScrollTo(offset);
    }
}
