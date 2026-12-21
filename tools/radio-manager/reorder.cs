using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Threading;

partial class Manager {
    readonly DispatcherTimer scrollTimer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(100)};
    Thumb activeGrip;
    Station dragged;
    ListBoxItem sourceItem;
    bool ManualOrder() {return checking==null && view=="Library" && !moving && Box("Sort").SelectedIndex==0 && visible.Count>1;}
    void SetupDrag() {
        // 只监听频道手柄，避免把勾选框或滚动条的拖动误判为排序。
        list.AddHandler(Thumb.DragStartedEvent,new DragStartedEventHandler((s,e)=>{
            var grip=e.OriginalSource as Thumb;
            if(grip==null || grip.Name!="Grip" || !ManualOrder()) return;
            sourceItem=ItemsControl.ContainerFromElement(list,grip) as ListBoxItem;
            if(sourceItem==null) return;
            // 自动滚动时保留源行，避免虚拟列表回收正在捕获鼠标的手柄。
            VirtualizingPanel.SetIsContainerVirtualizable(sourceItem,false);
            activeGrip=grip;
            dragged=(Station)grip.DataContext;
            list.SelectedItem=dragged;
            list.Focus();
            scrollTimer.Start();
        }));
        list.AddHandler(Thumb.DragDeltaEvent,new DragDeltaEventHandler((s,e)=>{
            if(activeGrip!=null && activeGrip==e.OriginalSource) Insertion(Mouse.GetPosition(list));
        }));
        list.AddHandler(Thumb.DragCompletedEvent,new DragCompletedEventHandler((s,e)=>{
            if(activeGrip==null || activeGrip!=e.OriginalSource) return;
            var row=dragged;
            int slot=e.Canceled?-1:Insertion(Mouse.GetPosition(list));
            activeGrip=null;
            VirtualizingPanel.SetIsContainerVirtualizable(sourceItem,true);
            sourceItem=null;
            dragged=null;
            scrollTimer.Stop();
            Show("DropLine",false);
            if(slot>=0) Run(()=>DropAt(row,slot));
        }));
        scrollTimer.Tick+=(s,e)=>{
            var p=Mouse.GetPosition(list);
            if(p.X<0 || p.X>=list.ActualWidth || p.Y<0 || p.Y>=list.ActualHeight) return;
            var viewer=Viewer(list);
            if(viewer==null) return;
            if(p.Y<24) viewer.LineUp();
            else if(p.Y>list.ActualHeight-24) viewer.LineDown();
            else return;
            list.UpdateLayout();
            Insertion(p);
        };
        window.PreviewKeyDown+=(s,e)=>{
            if(activeGrip!=null && e.Key==Key.Escape) {activeGrip.CancelDrag();e.Handled=true;}
        };
        list.PreviewKeyDown+=(s,e)=>{
            if(!ManualOrder() || activeGrip!=null || Keyboard.Modifiers!=ModifierKeys.Alt || list.SelectedIndex<0) return;
            var key=e.Key==Key.System?e.SystemKey:e.Key;
            int index=list.SelectedIndex;
            int slot;
            if(key==Key.Up) slot=index-1;
            else if(key==Key.Down) slot=index+2;
            else if(key==Key.Home) slot=0;
            else if(key==Key.End) slot=visible.Count;
            else return;
            e.Handled=true;
            if(!e.IsRepeat) Run(()=>DropAt((Station)list.SelectedItem,slot));
        };
    }

    // 按指针在目标行的上半或下半决定插入线，空白区允许放到末尾。
    int Insertion(Point p) {
        Show("DropLine",false);
        if(!ManualOrder() || !new Rect(list.RenderSize).Contains(p)) return -1;
        // 直接按已布局行的几何位置判断，避免鼠标捕获期间命中拖动源。
        int index=(int)Offset();
        double y=0;
        for(;index<visible.Count;index++) {
            var item=list.ItemContainerGenerator.ContainerFromIndex(index) as ListBoxItem;
            if(item==null) return -1;
            double top=item.TranslatePoint(new Point(),list).Y;
            if(p.Y<top+item.ActualHeight/2) { y=top;break; }
            y=top+item.ActualHeight;
            if(p.Y<y) {++index;break;}
        }
        y=Math.Max(0,Math.Min(list.ActualHeight-3,y-1));
        var line=Find<Border>("DropLine");
        line.Margin=new Thickness(0,y,18,0);
        line.Visibility=Visibility.Visible;
        return index;
    }
    void DropAt(Station row,int slot) {
        if(!ManualOrder() || slot<0 || slot>visible.Count) return;
        int start=visible.IndexOf(row);
        if(start<0) return;
        int end=slot>start?slot-1:slot;
        if(start==end) return;
        var order=visible.ToList();
        order.RemoveAt(start);
        order.Insert(end,row);
        ApplyOrder(order,I18n.Text("已将「")+row.Caption+I18n.Text("」移至当前列表第 ")+(end+1)+I18n.Text(" 位"));
        list.SelectedItem=row;
        ++revision;
        list.ScrollIntoView(row);
        list.Focus();
    }
}
