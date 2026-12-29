# Runs the moods in rgb_moods.inc on Windows, without a C compiler: the file is also valid C#.
# Checks range, movement, smoothness and total LED load, and draws a contact sheet to look at.
#   .\test-moods.ps1 -Out moods.png
param([string]$Source="$PSScriptRoot\..\zmk-files\app\src\rgb_moods.inc",[string]$Out="$PWD\moods.png",[int]$Step=36)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$body=[IO.File]::ReadAllText($Source)
$names=@([regex]::Matches($body,'static int mood_(\w+)\(')|ForEach-Object{$_.Groups[1].Value})
$table=($names|ForEach-Object{"new Func<int,int,int,int>(mood_$_)"}) -join ','
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System; using System.Drawing; using System.Drawing.Imaging;
public static class Moods { checked_
$body
  public static Func<int,int,int,int>[] All = { $table };
  // Same layout as mood_key_position() in rgb_underglow.c
  public static int[] Key(int p) {
    int o; if (p < 10) return new[]{0, p < 5 ? p : p+8};
    if (p < 46) { int r = (p-10)/12; o = (p-10)%12; return new[]{r+1, o < 6 ? o : o+6}; }
    if (p < 64) return new[]{4,p-46}; o = p-64; return new[]{5, o < 5 ? o : o < 11 ? o+1 : o+2}; }
  static double Sum(int c) { return ((c>>16&255)+(c>>8&255)+(c&255))/255.0; }
  public static string Check(int m) {
    var f = All[m]; double tot = 0, peak = 0, low = 9; int jumps = 0, still = 0, n = 0; var last = new int[80];
    for (int s = 0; s < 65536; s += 3, n++) { double load = 0; int diff = 0;
      for (int k = 0; k < 80; k++) { var q = Key(k); int c = f(s,q[0],q[1]); if (c < 0 || c > 0xFFFFFF) return "out of range at " + s; load += Sum(c);
        if (s > 0) { int d = Math.Max(Math.Abs((c>>16&255)-(last[k]>>16&255)),Math.Max(Math.Abs((c>>8&255)-(last[k]>>8&255)),Math.Abs((c&255)-(last[k]&255)))); diff += d; if (d > 110) jumps++; } last[k] = c; }
      load /= 80; tot += load; peak = Math.Max(peak,load); low = Math.Min(low,load); if (s > 0 && diff == 0) still++; }
    return string.Format("load mean {0:0.00} peak {1:0.00} low {2:0.00}  hard jumps {3:0.00}% of key-frames  still frames {4:0}%",tot/n,peak,low,100.0*jumps/(n*80.0),100.0*still/n); }
  public static void Sheet(string path, string[] names) {
    int cw = 9, w = 18*cw+14, h = 6*cw+22, cols = 7;
    using (var b = new Bitmap(cols*w+90,All.Length*h)) using (var g = Graphics.FromImage(b)) using (var ft = new Font("Segoe UI",8)) {
      g.Clear(Color.Black);
      for (int m = 0; m < All.Length; m++) { g.DrawString(names[m],ft,Brushes.White,2,m*h+20);
        for (int t = 0; t < cols; t++) for (int k = 0; k < 80; k++) { var q = Key(k); int c = All[m](1500+t*$Step,q[0],q[1]);
          Func<int,int> sh = v => (int)(255*Math.Pow(v/255.0,0.6)); using (var br = new SolidBrush(Color.FromArgb(sh(c>>16&255),sh(c>>8&255),sh(c&255)))) g.FillRectangle(br,90+t*w+q[1]*cw,m*h+8+q[0]*cw,cw-1,cw-1); } }
      b.Save(path,ImageFormat.Png); } }
}
"@.Replace('checked_','')
for($i=0;$i -lt $names.Count;$i++){ '{0,-13} {1}' -f $names[$i],[Moods]::Check($i) }
[Moods]::Sheet($Out,[string[]]$names); "Sheet (each picture $([math]::Round($Step/120,1)) s apart): $Out"
