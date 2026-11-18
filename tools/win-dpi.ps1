# Windows display helper for the DPI test.  Usage:  win-dpi.ps1 -Scale 150 [-Width 1920 -Height 1080]
param([int]$Scale = 100, [int]$Width = 0, [int]$Height = 0)
Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices;
public static class DpiTool {
  [DllImport("user32.dll")] static extern int GetDisplayConfigBufferSizes(uint flags, out uint np, out uint nm);
  [DllImport("user32.dll")] static extern int QueryDisplayConfig(uint flags, ref uint np, IntPtr paths, ref uint nm, IntPtr modes, IntPtr topo);
  [DllImport("user32.dll")] static extern int DisplayConfigGetDeviceInfo(IntPtr p);
  [DllImport("user32.dll")] static extern int DisplayConfigSetDeviceInfo(IntPtr p);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool EnumDisplaySettings(string dev, int mode, IntPtr dm);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int ChangeDisplaySettings(IntPtr dm, int flags);
  static readonly int[] V = {100,125,150,175,200,225,250,300,350,400,450,500};
  public static string SetScale(int pct) {
    uint np, nm; int r = GetDisplayConfigBufferSizes(2, out np, out nm); if (r != 0) return "GetDisplayConfigBufferSizes " + r;
    IntPtr paths = Marshal.AllocHGlobal((int)np * 72), modes = Marshal.AllocHGlobal((int)nm * 64);
    r = QueryDisplayConfig(2, ref np, paths, ref nm, modes, IntPtr.Zero); if (r != 0 || np == 0) return "QueryDisplayConfig " + r;
    int lowAdapter = Marshal.ReadInt32(paths, 0), highAdapter = Marshal.ReadInt32(paths, 4), srcId = Marshal.ReadInt32(paths, 8);
    IntPtr g = Marshal.AllocHGlobal(32);   // header: type(4) size(4) luid(8) id(4) + min,cur,max (12)
    for (int i = 0; i < 32; i++) Marshal.WriteByte(g, i, 0);
    Marshal.WriteInt32(g, 0, -3); Marshal.WriteInt32(g, 4, 32); Marshal.WriteInt32(g, 8, lowAdapter); Marshal.WriteInt32(g, 12, highAdapter); Marshal.WriteInt32(g, 16, srcId);
    r = DisplayConfigGetDeviceInfo(g); if (r != 0) return "GetDpiScale " + r;
    int min = Marshal.ReadInt32(g, 20), cur = Marshal.ReadInt32(g, 24), max = Marshal.ReadInt32(g, 28);
    int recIdx = -min, want = Array.IndexOf(V, pct); if (want < 0) return "bad pct";
    int rel = want - recIdx; if (rel < min) rel = min; if (rel > max) rel = max;
    IntPtr s = Marshal.AllocHGlobal(24);
    for (int i = 0; i < 24; i++) Marshal.WriteByte(s, i, 0);
    Marshal.WriteInt32(s, 0, -4); Marshal.WriteInt32(s, 4, 24); Marshal.WriteInt32(s, 8, lowAdapter); Marshal.WriteInt32(s, 12, highAdapter); Marshal.WriteInt32(s, 16, srcId); Marshal.WriteInt32(s, 20, rel);
    r = DisplayConfigSetDeviceInfo(s);
    return "dpi min=" + min + " cur=" + cur + " max=" + max + " -> rel=" + rel + " (" + V[Math.Max(0, Math.Min(V.Length - 1, recIdx + rel))] + "%) result=" + r;
  }
  public static string SetRes(int w, int h) {
    IntPtr dm = Marshal.AllocHGlobal(220); for (int i = 0; i < 220; i++) Marshal.WriteByte(dm, i, 0);
    Marshal.WriteInt16(dm, 68, 220);
    if (!EnumDisplaySettings(null, -1, dm)) return "EnumDisplaySettings failed";
    Marshal.WriteInt32(dm, 172, w); Marshal.WriteInt32(dm, 176, h); Marshal.WriteInt32(dm, 72, 0x80000 | 0x100000);
    return "ChangeDisplaySettings " + ChangeDisplaySettings(dm, 0);
  }
}
"@
if ($Width -gt 0) { "res: " + [DpiTool]::SetRes($Width, $Height); Start-Sleep -Seconds 2 }
"scale: " + [DpiTool]::SetScale($Scale)
