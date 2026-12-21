using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

partial class Manager {
    // 接口只提供偏移量，页码上限由偏移量的整数范围决定。
    const int MAX_PAGE_INDEX=(Int32.MaxValue-RadioDirectory.PAGE-1)/RadioDirectory.PAGE;
    int lastNonempty=-1;

    void InitPager() {
        On("FirstPage",()=>Fetch(0));
        On("BackPage",()=>Fetch(page-1));
        On("Forward",()=>Fetch(page+1));
        On("Jump",JumpPage);
        On("ReturnPage",()=>Fetch(lastNonempty));
        Field("PageInput").KeyDown+=(s,e)=>{
            if(e.Key!=Key.Enter) return;
            e.Handled=true;
            Run(JumpPage);
        };
    }

    void JumpPage() {
        var field=Field("PageInput");
        int target;
        if(!Int32.TryParse(field.Text.Trim(),out target) || target<1 || target>MAX_PAGE_INDEX+1) {
            Label("Count").Text=I18n.Text("请输入有效的正整数页码");
            field.Focus();
            field.SelectAll();
            return;
        }
        Fetch(target-1);
    }

    void UpdatePager(bool ready,bool empty) {
        Btn("FirstPage").IsEnabled=Btn("BackPage").IsEnabled=page>0;
        Btn("Forward").IsEnabled=ready && more && page<MAX_PAGE_INDEX;
        var host=Find<StackPanel>("PageNumbers");
        host.Children.Clear();
        int count=page>=9999?3:5;
        int last=ready && !more?page:Math.Min(MAX_PAGE_INDEX,Math.Max(count-1,page+count/2));
        int first=Math.Max(0,last-count+1);
        for(int i=first;i<=last;i++) {
            int index=i;
            bool current=index==page;
            var button=new Button {
                Content=(index+1).ToString(),MinWidth=30,Height=30,Padding=new Thickness(6,0,6,0),
                Margin=new Thickness(1,0,1,0),ToolTip=I18n.Text("第 ")+(index+1)+I18n.Text(" 页")
            };
            if(current) {
                button.Style=(Style)window.FindResource("Accent");
                button.IsHitTestVisible=false;
                button.Focusable=false;
            } else {
                button.Background=Brushes.Transparent;
                button.Click+=(s,e)=>Run(()=>Fetch(index));
            }
            host.Children.Add(button);
        }
        bool canReturn=empty && lastNonempty>=0 && lastNonempty!=page;
        Show("ReturnPage",canReturn);
        if(canReturn) Btn("ReturnPage").Content=I18n.Text("返回第 ")+(lastNonempty+1)+I18n.Text(" 页");
    }

    // 只比较已缓存的相邻页，不为去重补发请求，也不改变服务端的分页偏移。
    List<Station> PageRows(List<Station> data) {
        var previous=page>0?cache.Read(searchFilter,page-1):null;
        if(previous==null) return data.ToList();
        return data.Where(row=>!previous.Rows.Any(p=>p.url==row.url ||
            (!String.IsNullOrEmpty(row.source) && p.source==row.source))).ToList();
    }
}
