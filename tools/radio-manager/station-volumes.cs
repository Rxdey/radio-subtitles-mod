using System;
using System.Collections.Generic;
using System.Windows.Controls;
using System.IO;
using System.Text;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Web.Script.Serialization;
using System.Windows.Threading;

partial class Manager {
    [DllImport("RadioPreview.dll",CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern int SaveStationVolume(string folder,string id,int value,StringBuilder error);

    readonly DispatcherTimer levelTimer=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(400)};
    Dictionary<string,int> levels=new Dictionary<string,int>();
    DateTime levelTime,configTime;
    int globalVolume=80;
    bool loadingLevel,levelDirty,levelEditing;
    string editorId;
    Slider Gain { get {return Find<Slider>("StationGain");} }
    CheckBox Inherit {get {return Flag("FollowGlobal");} }

    void InitVolumes(bool isolated) {
        Gain.ValueChanged+=(s,e)=>LevelChanged();
        Inherit.Checked+=(s,e)=>LevelChanged();
        Inherit.Unchecked+=(s,e)=>LevelChanged();
        Find<Slider>("Volume").ValueChanged+=(s,e)=>UpdatePreviewVolume();
        levelTimer.Tick+=(s,e)=>RefreshVolumes();
        if(!isolated) window.Loaded+=(s,e)=>levelTimer.Start();
        window.Closed+=(s,e)=>levelTimer.Stop();
    }

    // 监听音量独立于频道增益，绝不将桌面播放器滑块写入游戏配置。
    void UpdatePreviewVolume() {
        var monitor=Find<Slider>("Volume").Value;
        var level=globalVolume;
        if(playing!=null) {
            var id=playing.id;
            if(levelEditing && id==editorId) level=Inherit.IsChecked==true?globalVolume:(int)Gain.Value;
            else if(levels.ContainsKey(id)) level=levels[id];
        }
        volume=(int)Math.Round(monitor*level/100.0);
    }
    void LoadEditorLevel() {
        int value;
        bool custom=levels.TryGetValue(editorId,out value);
        loadingLevel=true;
        try {
            Inherit.IsChecked=!custom;
            Gain.Value=custom?value:globalVolume;
            Gain.IsEnabled=custom;
        } finally {loadingLevel=false;}
        UpdatePreviewVolume();
    }
    void LevelChanged() {
        if(loadingLevel || !levelEditing) return;
        levelDirty=true;
        Gain.IsEnabled=Inherit.IsChecked!=true;
        if(!Gain.IsEnabled) Gain.Value=globalVolume;
        UpdatePreviewVolume();
    }
    void SaveLevel() {
        if(!levelDirty) return;
        var error=new StringBuilder(1024);
        var value=Inherit.IsChecked==true?-1:(int)Gain.Value;
        if(SaveStationVolume(catalog.Folder,editorId,value,error)!=0)
            throw new IOException(error.ToString());
        levelDirty=false;
        RefreshVolumes(true);
    }
    static int ReadGlobal(string path) {
        if(!File.Exists(path)) return 80;
        bool music=false;
        foreach(var raw in File.ReadLines(path)) {
            var line=raw.Trim();
            if(line.StartsWith("[")) music=String.Equals(line,"[Music]",StringComparison.OrdinalIgnoreCase);
            if(!music) continue;
            var parts=line.Split(new[]{'='},2);
            int level;
            if(parts.Length==2 && String.Equals(parts[0].Trim(),"Volume",StringComparison.OrdinalIgnoreCase)
               && Int32.TryParse(parts[1],out level) && level>=0 && level<=200) return level;
        }
        return 80;
    }
    static Dictionary<string,int> ReadLevels(string path) {
        if(!File.Exists(path)) return new Dictionary<string,int>();
        using(var file=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
        using(var reader=new StreamReader(file, new UTF8Encoding(false,true))) {
            if(file.Length>2097152) throw new InvalidDataException("station-volumes.json > 2 MB");
            var data=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(reader.ReadToEnd());
            if(data==null) throw new InvalidDataException("station-volumes.json");
            var result=new Dictionary<string,int>();
            foreach(var pair in data) {
                if(!(pair.Value is int) || (int)pair.Value<0 || (int)pair.Value>200)
                    throw new InvalidDataException("station-volumes.json: "+pair.Key);
                result.Add(pair.Key,(int)pair.Value);
            }
            return result;
        }
    }
    void SetBadge(Station row) {
        int value;
        row.LevelLabel=levels.TryGetValue(row.id,out value)?value+"%  ":"";
    }
    // 游戏端保存时原子替换文件。仅在内容更新后刷新，保留尚未提交的编辑。
    void RefreshVolumes(bool force=false) {
        try {
            var ini=Path.Combine(catalog.Folder,"config.ini");
            var path=Path.Combine(catalog.Folder,"station-volumes.json");
            var a=File.GetLastWriteTimeUtc(ini);
            var b=File.GetLastWriteTimeUtc(path);
            if(!force && a==configTime && b==levelTime) return;
            if(force || a!=configTime) globalVolume=ReadGlobal(ini);
            if(force || b!=levelTime) {
                levels=ReadLevels(path);
                foreach(var s in visible) SetBadge(s);
                list.Items.Refresh();
            }
            configTime=a;
            levelTime=b;
            if(levelEditing && !levelDirty) LoadEditorLevel();
            else if(levelEditing && Inherit.IsChecked==true) Gain.Value=globalVolume;
            UpdatePreviewVolume();
        } catch(Exception ex) {
            Trace.WriteLine(ex);
            Status(ex.Message);
        }
    }
}
