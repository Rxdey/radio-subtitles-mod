using System.IO;
using System.Windows;
using System.Windows.Controls;

partial class Manager {
    static void CheckVolumes() {
        var dir=Scratch();
        var ini=Path.Combine(dir,"config.ini");
        File.WriteAllText(ini,"[Music]\nVolume=80\n");
        var app=new Manager(dir,true);
        app.Favorite(new Station{id="jazz",name="Jazz Radio",url="https://example.org/live"});
        app.Favorite(new Station{id="rock",name="Rock Radio",url="https://example.org/rock"});
        app.playing=app.catalog.Rows[0];
        app.Find<Slider>("Volume").Value=50;
        app.Edit(app.playing);
        Require(!app.Gain.IsEnabled && app.Gain.Value==80 && app.volume==40,"Initial global volume");
        var stationFile=Path.Combine(dir,"stations.json");
        var before=File.GetLastWriteTimeUtc(stationFile);
        app.Inherit.IsChecked=false;
        app.Gain.Value=135;
        Require(app.volume==68,"Station preview with independent monitor");
        Screenshot((FrameworkElement)app.window.Content,"station-volume.png");
        app.SaveEdit();
        Require(File.GetLastWriteTimeUtc(stationFile)==before,"Volume must not rewrite station catalog");
        var file=Path.Combine(dir,"station-volumes.json");
        Require(ReadLevels(file)["jazz"]==135 && app.visible[0].LevelLabel.Contains("135%"),"Save station gain");
        app.Edit(app.catalog.Rows[0]);
        app.Gain.Value=0;
        Require(app.volume==0,"Mute station");
        app.Panel("Home");
        Require(app.volume==68 && ReadLevels(file)["jazz"]==135,"Cancel restores preview");
        File.WriteAllText(ini,"[Music]\nVolume=115\n");
        File.WriteAllText(file,"{\"jazz\":200,\"rock\":0}");
        File.SetLastWriteTimeUtc(file,System.DateTime.UtcNow.AddSeconds(2));
        app.RefreshVolumes();
        Require(app.volume==100 && app.globalVolume==115,"Live game changes");
        app.Edit(app.catalog.Rows[0]);
        app.Inherit.IsChecked=true;
        app.SaveEdit();
        var levels=ReadLevels(file);
        Require(app.volume==58 && !levels.ContainsKey("jazz") && levels["rock"]==0,"Reset preserves other overrides");
        app.Edit(null);
        app.Field("NameField").Text="New";
        app.Field("Url").Text="https://example.org/new";
        app.Inherit.IsChecked=false;
        app.Gain.Value=15;
        app.SaveEdit();
        Require(ReadLevels(file)[app.catalog.Rows[2].id]==15,"New channel ID");
    }
}
