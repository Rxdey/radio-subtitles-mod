using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

sealed class RadioSignal : INotifyPropertyChanged {
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    delegate int Cancel();
    [DllImport("RadioPreview.dll",CharSet=CharSet.Unicode,ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
    static extern int ProbeRadio(string input,Cancel cancel,StringBuilder result);

    public event PropertyChangedEventHandler PropertyChanged;
    public string Color {get; private set;}
    public string Hint {get; private set;}
    internal DateTime Checked;
    internal bool Success;
    internal string Host,Route;
    internal RadioSignal(string host,string route) {
        Host=host;
        Route=route;
        Show("#B7BBD0",I18n.Text("点击检测音频连接 · ")+route);
    }
    internal void Show(string color,string hint) {
        Color=color;
        Hint=hint;
        var notify=PropertyChanged;
        if(notify!=null) notify(this,new PropertyChangedEventArgs(""));
    }
    internal sealed class Result {
        internal long Ms;
        internal string Codec,Error;
    }
    internal static bool IsHls(Station row) {
        return String.Equals(row.format,"HLS",StringComparison.OrdinalIgnoreCase)
            || row.url.IndexOf(".m3u8",StringComparison.OrdinalIgnoreCase)>=0;
    }
    internal static int LimitMs(Station row) {return IsHls(row)?15000:10000;}
    // 后台线程直接使用试听解码器。检测只读到首帧，整条播放列表共享超时。
    internal static Result Measure(Station row,Network net,ProxyRule rule,CancellationToken token) {
        var watch=Stopwatch.StartNew();
        int limit=LimitMs(row);
        // 只覆盖检测请求的超时，保留原有代理，不修改试听和游戏的配置。
        var options=new Network {proxy=net.proxy,connectTimeoutMs=limit,bufferMs=net.bufferMs};
        var result=new Result();
        try {
            if(token.IsCancellationRequested) return null;
            string input=Audio.Validate(row,options,rule);
            var message=new StringBuilder(1024);
            int code=ProbeRadio(input,()=>token.IsCancellationRequested || watch.ElapsedMilliseconds>=limit?1:0,message);
            if(token.IsCancellationRequested) return null;
            if(code==2 || watch.ElapsedMilliseconds>=limit) result.Error=I18n.Text("等待音频超时（")+(limit/1000)+I18n.Text(" 秒）");
            else if(code==0) result.Codec=message.ToString();
            else result.Error=I18n.Audio(message.ToString());
        } catch(Exception e) {
            Trace.WriteLine(e);
            result.Error=e.Message;
        }
        result.Ms=watch.ElapsedMilliseconds;
        return result;
    }
    internal void Apply(Result result,bool hls) {
        Checked=DateTime.UtcNow;
        Success=result.Error==null;
        long ms=result.Ms;
        bool fast=ms<=(hls?3000:1200),medium=ms<=(hls?6000:3000);
        string color=!Success?"#DB455A":fast?"#13996B":medium?"#C89807":"#EA7A22";
        string info=Success?(fast?I18n.Text("快速"):medium?I18n.Text("一般"):I18n.Text("较慢"))+I18n.Text(" · 音频首帧 ")+ms+" ms · "+result.Codec:
            I18n.Text("检测失败 · ")+ms+" ms · "+result.Error;
        Show(color,info+"\n"+Route+" · "+Checked.ToLocalTime().ToString("HH:mm:ss")+I18n.Text(" · 点击重新检测"));
    }
}
