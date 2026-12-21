using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;

partial class Manager {
    static void CheckInteractions(Manager app,string folder) {
        var enabled=app.catalog.Rows.Select(s=>s.enabled).ToArray();
        app.GroupForm("夜间电台");
        app.Box("GroupMode").SelectedIndex=2;
        Screenshot((FrameworkElement)app.window.Content,"group.png");
        app.SaveGroup();
        app.GroupForm("夜间电台");
        app.Field("GroupName").Text="夜间";
        app.SaveGroup();
        var data=new Catalog(folder);
        Require(data.Route("夜间").mode=="proxy" && data.Route("夜间电台")==null,"Group rename lost proxy");
        app.Navigate("Library",Catalog.DEFAULT);
        app.BeginMove(null);
        app.Field("Query").Text="Radio";
        app.SetPicked(true);
        int count=app.picked.Count;
        app.Box("MoveTarget").SelectedItem="夜间";
        Screenshot((FrameworkElement)app.window.Content,"move.png");
        app.CommitMove();
        data=new Catalog(folder);
        Require(count>=2 && data.Rows.Count(s=>s.group=="夜间")==count+1 &&
            enabled.SequenceEqual(data.Rows.Select(s=>s.enabled)),"Move changed enabled states");
        app.Navigate("Library",null);
        app.BeginMove(app.catalog.Rows[1]);
        app.Box("MoveTarget").IsDropDownOpen=false;
        app.Box("MoveTarget").Text="临时分组";
        app.CommitMove();
        Require(new Catalog(folder).Rows[1].group=="临时分组","Quick move failed");
        app.Btn("Undo").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Require(!new Catalog(folder).Groups.Contains("临时分组"),"Move undo failed");
        var baseline=app.catalog.Rows.ToArray();
        app.Field("Query").Text="Radio";
        var filtered=app.visible.ToArray();
        Screenshot((FrameworkElement)app.window.Content,"reorder.png");
        var item=app.list.ItemContainerGenerator.ContainerFromIndex(1) as ListBoxItem;
        Require(item!=null && app.Insertion(item.TranslatePoint(new Point(32,3),app.list))==1 &&
            app.Insertion(item.TranslatePoint(new Point(32,item.ActualHeight-2),app.list))==2,"Drop marker");
        app.Show("DropLine",false);
        app.DropAt(filtered[0],filtered.Length);
        Require(app.visible.Last()==filtered[0] && new Catalog(folder).Rows.Select(s=>s.id).SequenceEqual(app.catalog.Rows.Select(s=>s.id)),"Save drag order");
        for(int i=0;i<baseline.Length;i++)
            if(!filtered.Contains(baseline[i])) Require(baseline[i]==app.catalog.Rows[i],"Drag changed hidden station");
        app.DropAt(filtered[0],0);
        Require(app.catalog.Rows.SequenceEqual(baseline),"Move to top");
        app.DropAt(filtered[0],2);
        app.Btn("Undo").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Require(app.catalog.Rows.SequenceEqual(baseline),"Undo drag");
        app.Box("Sort").SelectedIndex=5;
        Require(!app.ManualOrder(),"Manual sorting available in preview");
        Require(filtered.Length>=2 && app.visible.SequenceEqual(filtered.Reverse()) &&
            app.catalog.Rows.SequenceEqual(baseline),"Sorting changed saved order prematurely");
        app.SaveOrder();
        var restored=new Catalog(folder);
        Require(restored.Rows.Where(s=>filtered.Any(f=>f.id==s.id)).Select(s=>s.id)
            .SequenceEqual(filtered.Reverse().Select(s=>s.id)),"Save order");
        for(int i=0;i<baseline.Length;i++)
            if(!filtered.Contains(baseline[i])) Require(baseline[i].id==restored.Rows[i].id,"Hidden row moved");
        app.Btn("Undo").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Require(app.catalog.Rows.SequenceEqual(baseline),"Undo sort");
        app.BeginMove(null);
        app.SetPicked(true);
        app.Field("Query").Text="Jazz";
        app.DeleteConfirmed(app.catalog.Rows.Where(s=>app.picked.Contains(s.id)).ToArray());
        Require(new Catalog(folder).Rows.Count==baseline.Length-filtered.Length,"Batch delete");
        app.Btn("Undo").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Require(app.catalog.Rows.SequenceEqual(baseline) && enabled.SequenceEqual(app.catalog.Rows.Select(s=>s.enabled)),"Undo delete");
        app.ResetSearch();
        var sample=app.catalog.Rows[0].Clone();
        const string key="&name=demo";
        app.cache.Save(key,2,new List<Station>{sample},true);
        app.cache=new DirectoryCache(Path.Combine(folder,"test-cache"));
        app.searchFilter=key;
        app.lastQuery="demo";
        app.page=2;
        app.Navigate("Discover",null);
        Require(app.fromCache && app.more && app.visible.Count==1 && app.Field("Query").Text=="demo","Cache restore failed");
        app.cache.Save(key,19,new List<Station>{sample},true);
        app.cache.Save(key,20,new List<Station>{sample,app.catalog.Rows[1].Clone()},false);
        app.cache.Save(key,998,new List<Station>(),false);
        app.Field("PageInput").Text="20";
        app.JumpPage();
        Require(app.page==19 && app.Btn("Forward").IsEnabled,"Page jump");
        Screenshot((FrameworkElement)app.window.Content,"pages.png");
        app.Btn("Forward").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Require(app.page==20 && app.visible.Count==1 && app.visible[0].url!=sample.url && !app.Btn("Forward").IsEnabled,"Last page or duplicate");
        app.Field("PageInput").Text="999";
        app.JumpPage();
        Require(app.visible.Count==0 && app.Btn("ReturnPage").Visibility==Visibility.Visible,"Empty result");
        app.Btn("ReturnPage").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Require(app.page==20 && app.visible.Count==1,"Return from empty page");
        app.Field("PageInput").Text="2147483647";
        app.JumpPage();
        Require(app.page==20,"Invalid page accepted");
        app.Fetch(2);
        var row=app.visible[0];
        var heart=new Button{Tag="fav",DataContext=row};
        app.RowAction(heart);
        Require(app.catalog.Match(row)==null && row.Heart.Contains("♡"),"Unfavorite failed");
        app.Btn("Undo").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Require(app.catalog.Match(row).group=="夜间" && app.catalog.Match(row).headers.Count>0,"Undo lost details");
        app.cache.Clear();
        Require(app.cache.Read(key,2)==null && new DirectoryCache(Path.Combine(folder,"test-cache")).Read(key,2)==null,"Clear cache");
        app.Navigate("Library",null);
    }
}
