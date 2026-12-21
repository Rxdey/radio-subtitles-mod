using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;

partial class Manager {
    readonly HashSet<string> picked=new HashSet<string>();
    bool moving;
    Action undo;
    int groupPosition;
    void InitActions() {
        On("BatchMove",()=>BeginMove(null));
        On("MoveCancel",()=>EndMove(true));
        On("MoveConfirm",CommitMove);
        On("PickAll",()=>SetPicked(true));
        On("PickNone",()=>SetPicked(false));
        On("GroupUp",()=>GroupStep(-1));
        On("GroupDown",()=>GroupStep(1));
        On("Undo",()=>{
            var action=undo;
            if(action==null) return;
            Change(action);
            Notice(I18n.Text("已撤销"),null);
        });
        window.PreviewKeyDown+=(s,e)=>{
            if(e.Key==System.Windows.Input.Key.Escape && moving && !Box("MoveTarget").IsDropDownOpen) {
                Run(()=>EndMove(true));e.Handled=true;
            }
        };
    }
    void Notice(string message,Action restore) {
        undo=restore;
        Show("Undo",restore!=null);
        if(message!=null) Label("Count").Text=message;
    }
    void GroupStep(int step) {
        groupPosition+=step;
        Btn("GroupUp").IsEnabled=groupPosition>1;
        Btn("GroupDown").IsEnabled=groupPosition<catalog.Groups.Count-1;
        Label("GroupPosition").Text=I18n.Text("位置 ")+(groupPosition+1)+" / "+catalog.Groups.Count;
    }
    void BeginMove(Station one) {
        picked.Clear();
        moving=true;
        Btn("SwitchLanguage").IsEnabled=false;
        Notice(null,null);
        if(one!=null) picked.Add(one.id);
        var target=Box("MoveTarget");
        var keys=catalog.Groups.Where(g=>g!=(one==null?group:one.group)).ToArray();
        target.Tag=keys;
        target.ItemsSource=keys.Select(I18n.Group).ToArray();
        target.SelectedIndex=-1;
        target.Text="";
        Show("Batch",false);
        Show("MoveBar",true);
        UpdateSort();
        Label("Sub").Text=I18n.Text("批量管理  /  勾选频道后可移动或删除。选择目标分组也可直接输入新名称。");
        UpdatePicks();
        if(one!=null) {target.Focus();target.IsDropDownOpen=target.Items.Count>0;}
    }
    void EndMove(bool update) {
        if(!moving) return;
        moving=false;
        Btn("SwitchLanguage").IsEnabled=true;
        picked.Clear();
        Show("MoveBar",false);
        Show("Batch",view=="Library");
        Label("Sub").Text=LIBRARY_HINT;
        UpdateSort();
        if(update) LocalRows();
    }
    void MoveSummary() {
        Label("PickCount").Text=I18n.Text("已选 ")+picked.Count+I18n.Text("，移至");
        int hidden=picked.Count-visible.Count(s=>picked.Contains(s.id));
        Label("Count").Text=hidden>0?I18n.Text("包含 ")+hidden+I18n.Text(" 个当前筛选未显示的频道，移动或删除时会一起处理。"):I18n.Text("当前 ")+visible.Count+I18n.Text(" 个频道，勾选仅用于本次批量操作。");
        Btn("MoveConfirm").IsEnabled=Btn("BatchDelete").IsEnabled=picked.Count>0;
    }
    void UpdatePicks() {
        foreach(var s in visible) {
            s.Moving=moving;
            s.Picked=picked.Contains(s.id);
        }
        MoveSummary();
        var offset=Offset();
        list.Items.Refresh();
        ScrollTo(offset);
    }
    void SetPicked(bool all) {
        if(all) foreach(var row in visible) picked.Add(row.id);
        else picked.Clear();
        UpdatePicks();
    }
    void CommitMove() {
        var box=Box("MoveTarget");
        var target=box.SelectedIndex<0?box.Text.Trim():((string[])box.Tag)[box.SelectedIndex];
        if(target.Length==0) {Box("MoveTarget").Focus();Label("Count").Text=I18n.Text("请选择目标分组或输入新名称");return;}
        var changes=catalog.Rows.Where(s=>picked.Contains(s.id) && s.group!=target).ToDictionary(s=>s,s=>s.group);
        if(changes.Count==0) {Label("Count").Text=I18n.Text("选择的频道都在这个分组中");return;}
        bool create=!catalog.Groups.Contains(target);
        EndMove(false);
        Change(()=>{
            if(create) catalog.Group(null,target);
            foreach(var row in changes.Keys) row.group=target;
        });
        Notice(I18n.Text("已将 ")+changes.Count+I18n.Text(" 个频道移至「")+I18n.Group(target)+I18n.Text("」"),()=>{
            foreach(var pair in changes) pair.Key.group=pair.Value;
            if(create) catalog.Groups.Remove(target);
        });
    }
    void Unfavorite(Station saved) {
        int index=catalog.Rows.IndexOf(saved);
        Change(()=>catalog.Rows.Remove(saved));
        Notice(I18n.Text("已取消收藏「")+saved.Caption+I18n.Text("」"),()=>catalog.Rows.Insert(index,saved));
    }
}
