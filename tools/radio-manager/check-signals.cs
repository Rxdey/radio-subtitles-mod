using System;
using System.Linq;
using System.Threading.Tasks;
using System.Collections.Generic;
using System.Diagnostics;
using System.Threading;
using System.Windows;
using System.Windows.Threading;

partial class Manager {
    static void WaitForChecks(Manager app,bool cancel) {
        var frame=new DispatcherFrame();
        var timer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(25)};
        var watch=Stopwatch.StartNew();
        timer.Tick+=(s,e)=>{
            if(cancel && watch.ElapsedMilliseconds>300) app.CancelChecks();
            if(app.checking==null || watch.ElapsedMilliseconds>7000) frame.Continue=false;
        };
        timer.Start();
        Dispatcher.PushFrame(frame);
        timer.Stop();
        Require(app.checking==null && app.Find<FrameworkElement>("Sidebar").IsEnabled,"Detection did not unlock");
        if(cancel) Require(watch.ElapsedMilliseconds<3000 && app.completed==0,"Cancellation did not interrupt transfer");
    }
    static void CheckQueue() {
        var rows=new[]{"a","b","c","d","e","a","f","g"}.Select(host=>new Station{Signal=new RadioSignal(host,"")}).ToList();
        var gates=new List<TaskCompletionSource<bool>>();
        var started=new List<string>();
        var work=RunChecks(rows,row=>{
            started.Add(row.Signal.Host);
            var gate=new TaskCompletionSource<bool>();
            gates.Add(gate);
            return gate.Task;
        },CancellationToken.None);
        Require(String.Join("",started)=="abcde","Expected five concurrent checks");
        gates[1].SetResult(true);
        gates[2].SetResult(true);
        Require(String.Join("",started)=="abcdefg","Slow host blocked the queue");
        gates[0].SetResult(true);
        Require(started.Count==8 && started.Last()=="a","Same host should resume after completion");
        for(int i=3;i<gates.Count;i++) gates[i].SetResult(true);
        Require(work.Status==TaskStatus.RanToCompletion,"Queue not drained");
    }
    static void CheckSignals(int port) {
        SynchronizationContext.SetSynchronizationContext(null);
        CheckQueue();
        SynchronizationContext.SetSynchronizationContext(new DispatcherSynchronizationContext());
        var app=new Manager(Scratch(),true);
        app.catalog.Net.proxy=new ProxyOptions {mode="http",host="127.0.0.1",port=port,enabled=false};
        app.catalog.SetRoute(Catalog.DEFAULT,new ProxyRule {mode="proxy"});
        string[] hosts={"radio","one","two","three","radio"};
        for(int i=0;i<hosts.Length;i++) {
            app.catalog.Rows.Add(new Station{id="demo"+i,name="Test "+i,
                url="http://"+hosts[i]+".invalid/"+(i==0?"live":i==2?"playlist.m3u8":"error"+i)});
        }
        app.LocalRows();
        Require(RadioSignal.LimitMs(app.visible[0])==10000 && RadioSignal.LimitMs(app.visible[2])==15000,"Probe timeouts");
        app.CheckStations(null);
        Require(!app.Find<FrameworkElement>("Sidebar").IsEnabled && !app.ManualOrder(),"Editing while detecting");
        WaitForChecks(app,false);
        var first=app.visible[0];
        Require(app.completed==5 && app.failed==3 && app.visible[2].Signal.Success && first.Signal.Hint.Contains("MP3") && app.visible[1].Signal.Hint.Contains("400"),"Decode or HTTP result");
        app.Bind(app.visible.Take(1).ToList());
        app.CheckStations(null);
        Require(app.checking==null && app.Label("Count").Text.Contains("30"),"Recent result not reused");
        app.CheckStations(first);
        WaitForChecks(app,false);
        Require(app.completed==1 && first.Signal.Success,"Single refresh");
        foreach(var row in app.catalog.Rows) row.url="http://radio.invalid/stall"+row.id;
        app.LocalRows();
        app.CheckStations(null);
        WaitForChecks(app,true);
        Require(app.visible.All(s=>s.Signal.Checked==default(DateTime)),"Cancelled signal cached");
    }
}
