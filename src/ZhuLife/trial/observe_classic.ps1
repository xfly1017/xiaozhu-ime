Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Diagnostics;
using System.Collections.Generic;
public class WindowSizes {
  delegate bool Callback(IntPtr h, IntPtr x);
  [DllImport("user32.dll")] static extern bool EnumWindows(Callback cb,IntPtr x);
  [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h,out int pid);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h,out Rect rc);
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h,StringBuilder b,int n);
  struct Rect {public int l,t,r,b;}
  public static void Run(){
    var names=new Dictionary<int,string>();
    foreach(var n in new[]{"ChatGPT","Weixin","WeaselServer"}) foreach(var p in Process.GetProcessesByName(n))names[p.Id]=n;
    string last="";
    var watch=Stopwatch.StartNew();
    while(watch.Elapsed.TotalSeconds<100){
      string line="";
      EnumWindows((h,x)=>{
        int pid;GetWindowThreadProcessId(h,out pid);
        if(!names.ContainsKey(pid))return true;
        var s=new StringBuilder(128);GetClassName(h,s,128);
        if(!s.ToString().Contains("FocusCandidate") && !s.ToString().StartsWith("ATL:") && !s.ToString().Contains("Weasel"))return true;
        Rect r;GetWindowRect(h,out r);
        line+=names[pid]+" "+s+" "+(r.r-r.l)+"x"+(r.b-r.t)+" "+IsWindowVisible(h)+" ";
        return true;
      },IntPtr.Zero);
      if(last!=line){Console.WriteLine(watch.ElapsedMilliseconds+" "+line);last=line;}
      System.Threading.Thread.Sleep(40);
    }
  }
}
'@
[WindowSizes]::Run()
