using System;
using System.Diagnostics;
using System.Threading.Tasks;
using System.Windows.Controls;

partial class Manager {
    volatile int generation,volume;
    bool previewing;
    Station playing;
    void Status(string text) {
        Label("Status").Text=text;
        Label("Status").ToolTip=text;
    }
    void Idle() {
        Label("Playing").Text=playing==null ? I18n.Text("选择一个电台") : playing.Caption;
        Status(I18n.Text("准备就绪   ·   播放音量独立于游戏"));
    }
    void Stop() {
        ++generation;
        previewing=false;
        Btn("Play").IsEnabled=checking==null;
        Btn("Play").Content=I18n.Text("▶   播放");
    }
    void Toggle() {
        if(previewing) { Stop(); Idle(); return; }
        if(checking!=null) return;
        var row=(Station)list.SelectedItem??playing??(visible.Count>0?visible[0]:null);
        if(row!=null) Start(row);
        else Navigate("Discover",null);
    }
    void Step(int offset) {
        if(visible.Count==0) return;
        int i=visible.FindIndex(s=>playing!=null && s.id==playing.id);
        var next=visible[i<0?0:(i+offset+visible.Count)%visible.Count];
        list.SelectedItem=next;
        list.ScrollIntoView(next);
        Start(next);
    }
    void Start(Station current,bool editingNow=false) {
        // 已收藏的搜索结果和历史记录使用最新的本地地址、请求头及分组代理。
        var saved=editingNow?null:catalog.Match(current);
        if(saved!=null) current=saved;
        string input=Audio.Validate(current,catalog.Net,editingNow || saved!=null ? catalog.Route(current.group):null);
        playing=current;
        Label("Playing").Text=current.Caption;
        history.RemoveAll(s=>s.url==current.url);
        history.Insert(0,current.Clone());
        if(history.Count>80) history.RemoveAt(80);
        int ticket=++generation;
        previewing=true;
        Btn("Play").Content=I18n.Text("■   停止");
        string name=current.Caption;
        Status(I18n.Text("正在连接…"));
        var slider=Find<Slider>("Volume");
        volume=(int)slider.Value;
        Task.Run(()=>{
            try {
                string last=null;
                Audio.Run(input,(state,title,codec,live)=>{
                    if(ticket!=generation) return -1;
                    state=I18n.Audio(state);
                    var line=String.IsNullOrEmpty(codec)?state:state+"   ·   "+codec;
                    if(last!=line+title) {
                        last=line+title;
                        window.Dispatcher.BeginInvoke(new Action(()=>{
                            if(ticket!=generation) return;
                            Label("Playing").Text=String.IsNullOrEmpty(title)?name:title;
                            Status(name+"   /   "+line);
                        }));
                    }
                    return volume;
                });
            } catch(Exception e) {
                Trace.WriteLine(e);
                window.Dispatcher.BeginInvoke(new Action(()=>{
                    if(ticket!=generation) return;
                    Stop();
                    Status(e.Message);
                }));
            }
        });
    }
}
