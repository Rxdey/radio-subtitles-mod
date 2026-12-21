using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Web.Script.Serialization;
using System.Text;
using System.Security.Cryptography;

partial class Manager {
    readonly Dictionary<string,RadioSignal> signals=new Dictionary<string,RadioSignal>();
    CancellationTokenSource checking;
    bool closeAfterChecks;
    int completed,failed;

    static string RouteLabel(string mode,ProxyRule groupRule,ProxyOptions global) {
        if(mode=="inherit" && groupRule!=null) {
            mode=groupRule.mode;
        }
        if(mode=="direct" || (mode=="inherit" && !global.enabled)) return I18n.Text("直连");
        return global.mode=="system"?I18n.Text("系统设置"):I18n.Text("全局代理 · ")+global.mode;
    }
    RadioSignal SignalFor(Station row) {
        var saved=catalog.Match(row);
        var current=saved??row;
        var rule=saved==null?null:catalog.Route(saved.group);
        // 仅按请求相关配置复用结果，避免把请求头写入发现缓存。
        var data=new JavaScriptSerializer().Serialize(new {current.url,current.headers,current.proxy,rule,global=catalog.Net.proxy,current.format});
        string key;
        using(var sha=SHA256.Create()) key=Convert.ToBase64String(sha.ComputeHash(Encoding.UTF8.GetBytes(data)));
        RadioSignal signal;
        if(!signals.TryGetValue(key,out signal)) {
            Uri uri;
            string host=Uri.TryCreate(current.url,UriKind.Absolute,out uri)?uri.Host:"";
            signal=new RadioSignal(host,RouteLabel(current.proxy,rule,catalog.Net.proxy));
            signals.Add(key,signal);
        }
        return signal;
    }
    void InitChecks() {
        On("CheckList",()=>CheckStations(null));
        On("CancelChecks",CancelChecks);
        window.Closing+=(s,e)=>{
            if(checking==null) return;
            e.Cancel=true;
            closeAfterChecks=true;
            CancelChecks();
        };
    }
    void CancelChecks() {
        if(checking==null) return;
        checking.Cancel();
        Btn("CancelChecks").IsEnabled=false;
        Label("Count").Text=I18n.Text("正在取消检测…");
    }
    void LockChecks(bool busy) {
        foreach(string id in new[]{"Sidebar","HeadBar","SearchBar","Filters","Batch","MoveBar","Pages","Undo","Prev","Next"})
            Find<FrameworkElement>(id).IsEnabled=!busy;
        Btn("Play").IsEnabled=!busy || previewing;
        Show("CheckProgress",busy);
        Show("Pages",!busy && view=="Discover");
        Btn("CancelChecks").IsEnabled=busy;
        if(busy) Btn("CancelChecks").Focus();
    }
    const int MAX_CHECKS=5;
    // 队列由界面线程维护。每个主机完成后才重新排队，空位立即交给下一个主机。
    static async Task DrainChecks(Queue<Queue<Station>> pending,Func<Station,Task> check,CancellationToken token) {
        while(!token.IsCancellationRequested && pending.Count>0) {
            var host=pending.Dequeue();
            await check(host.Dequeue());
            if(host.Count>0) pending.Enqueue(host);
        }
    }
    static Task RunChecks(IEnumerable<Station> rows,Func<Station,Task> check,CancellationToken token) {
        var pending=new Queue<Queue<Station>>(rows.GroupBy(s=>s.Signal.Host,StringComparer.OrdinalIgnoreCase)
            .Select(g=>new Queue<Station>(g)));
        return Task.WhenAll(Enumerable.Range(0,Math.Min(MAX_CHECKS,pending.Count))
            .Select(i=>DrainChecks(pending,check,token)));
    }
    async Task CheckOne(Station row,CancellationToken token) {
        var signal=row.Signal;
        string color=signal.Color,hint=signal.Hint;
        var saved=catalog.Match(row);
        var rule=saved==null?null:catalog.Route(saved.group);
        var current=saved??row;
        var net=catalog.Net;
        signal.Show("#4484EF",I18n.Text("正在等待音频首帧 · ")+signal.Route);
        var result=await Task.Run(()=>RadioSignal.Measure(current,net,rule,token));
        if(token.IsCancellationRequested || result==null) {
            signal.Show(color,hint);
            return;
        }
        signal.Apply(result,RadioSignal.IsHls(current));
        if(!signal.Success) failed++;
        var progress=Find<ProgressBar>("CheckBar");
        progress.Value=++completed;
        Label("Count").Text=I18n.Text("检测中   ")+completed+" / "+progress.Maximum+I18n.Text("    ·    失败 ")+failed;
    }
    async void CheckStations(Station single) {
        if(checking!=null || moving || (single==null && view!="Library")) return;
        var source=new CancellationTokenSource();
        checking=source;
        try {
            var rows=single==null?visible.GroupBy(s=>s.Signal).Select(g=>g.First()).ToList():new List<Station>{single};
            int total=rows.Count;
            if(single==null) rows.RemoveAll(s=>s.Signal.Success && s.Signal.Checked>DateTime.UtcNow.AddMinutes(-30));
            int cached=total-rows.Count;
            if(rows.Count==0) {
                Label("Count").Text=total==0?I18n.Text("当前没有可检测的频道"):I18n.Text("全部连接已在 30 分钟内检测成功，点击信号图标可重新检测");
                return;
            }
            LockChecks(true);
            completed=failed=0;
            var progress=Find<ProgressBar>("CheckBar");
            progress.Maximum=rows.Count;
            progress.Value=0;
            Label("Count").Text=I18n.Text("检测中   0 / ")+rows.Count;
            await RunChecks(rows,s=>CheckOne(s,source.Token),source.Token);
            Label("Count").Text=(source.IsCancellationRequested?I18n.Text("已取消"):I18n.Text("检测完成"))+I18n.Text("    ·    成功 ")+(completed-failed)+
                I18n.Text("    ·    失败 ")+failed+(cached>0?I18n.Text("    ·    缓存 ")+cached:"");
        } catch(Exception ex) {Error(ex);}
        finally {
            checking=null;
            source.Dispose();
            LockChecks(false);
            if(closeAfterChecks) window.Close();
        }
    }
}
