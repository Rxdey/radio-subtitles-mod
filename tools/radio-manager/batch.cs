using System;
using System.Windows;
using System.Windows.Controls;
using System.Collections.Generic;
using System.Linq;

partial class Manager {
    void SetupOrder() {
        var sort=Box("Sort");
        sort.ItemsSource=new[]{I18n.Text("切台顺序"),I18n.Text("名称 A → Z"),I18n.Text("名称 Z → A"),I18n.Text("按分组"),I18n.Text("已启用优先"),I18n.Text("倒序")};
        sort.SelectedIndex=0;
        sort.SelectionChanged+=(s,e)=>{
            if(loading || view!="Library") return;
            LocalRows();
            ScrollTo(0);
        };
        On("ApplySort",SaveOrder);
        On("BatchDelete",DeletePicked);
    }
    IEnumerable<Station> Sorted(IEnumerable<Station> rows) {
        if(view!="Library") return rows;
        switch(Box("Sort").SelectedIndex) {
            case 1: return rows.OrderBy(s=>s.Caption,StringComparer.CurrentCultureIgnoreCase);
            case 2: return rows.OrderByDescending(s=>s.Caption,StringComparer.CurrentCultureIgnoreCase);
            case 3: return rows.OrderBy(s=>catalog.Groups.IndexOf(s.group));
            case 4: return rows.OrderByDescending(s=>s.enabled);
            case 5: return rows.Reverse();
            default: return rows;
        }
    }
    void UpdateSort() {
        bool active=view=="Library" && !moving;
        list.Tag=ManualOrder()?"manual":null;
        if(active) Label("Sub").Text=Box("Sort").SelectedIndex==0?LIBRARY_HINT:I18n.Text("当前仅调整浏览顺序，选择「切台顺序」可手动拖动。");
        Show("Sort",active);
        Show("ApplySort",active && Box("Sort").SelectedIndex>0 && visible.Count>1);
        Show("Search",view=="Discover");
    }
    // 只改筛选结果占用的槽位，其他分组和搜索未命中的频道不移动。
    void SaveOrder() {
        ApplyOrder(visible.ToList(),I18n.Text("已保存当前 ")+visible.Count+I18n.Text(" 个频道的切台顺序"));
    }
    void ApplyOrder(List<Station> order,string message) {
        var included=new HashSet<Station>(order);
        var before=catalog.Rows.ToArray();
        loading=true;
        Box("Sort").SelectedIndex=0;
        loading=false;
        Change(()=>{
            int index=0;
            for(int i=0;i<catalog.Rows.Count;i++)
                if(included.Contains(catalog.Rows[i])) catalog.Rows[i]=order[index++];
        });
        Notice(message,()=>Restore(before));
    }
    void Restore(Station[] before) {
        catalog.Rows.Clear();
        catalog.Rows.AddRange(before);
    }
    void DeletePicked() {
        var chosen=catalog.Rows.Where(s=>picked.Contains(s.id)).ToArray();
        if(chosen.Length==0) return;
        int hidden=chosen.Count(s=>!visible.Contains(s));
        var summary=String.Join("、",chosen.Take(4).Select(s=>s.Caption))+(chosen.Length>4?I18n.Text(" 等"):"");
        string extra=hidden==0?"":I18n.Text("\n包含当前筛选未显示的 ")+hidden+I18n.Text(" 个频道。");
        if(Confirm(I18n.Text("从收藏删除这 ")+chosen.Length+I18n.Text(" 个频道？\n")+summary+extra+I18n.Text("\n分组和其他频道将保留。")))
            DeleteConfirmed(chosen);
    }
    void DeleteConfirmed(Station[] chosen) {
        var before=catalog.Rows.ToArray();
        var removed=new HashSet<Station>(chosen);
        EndMove(false);
        Change(()=>catalog.Rows.RemoveAll(removed.Contains));
        Notice(I18n.Text("已删除 ")+removed.Count+I18n.Text(" 个收藏频道"),()=>Restore(before));
    }
}
