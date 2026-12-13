param([Parameter(Mandatory)][string]$OutputPath)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$canvas = [Drawing.Bitmap]::new(512,512,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [Drawing.Graphics]::FromImage($canvas)
$ink = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(19,15,28))
$paper = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(255,250,245))
$pink = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(255,41,134))
$rim = [Drawing.Pen]::new($paper,11)
$groove = [Drawing.Pen]::new($paper,6)
$fine = [Drawing.Pen]::new([Drawing.Color]::FromArgb(73,64,83),3)
$notes = [Drawing.Drawing2D.GraphicsPath]::new([Drawing.Drawing2D.FillMode]::Winding)
try {
    # 黑胶唱片、镜面高光和连音符均按轮盘缩小后的可辨识度绘制。
    $g.SmoothingMode = [Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.Clear([Drawing.Color]::Transparent)
    $g.FillEllipse($ink,8,8,496,496)
    $g.DrawEllipse($rim,22,22,468,468)
    foreach ($radius in 156,176,196,216) {
        $g.DrawEllipse($fine,(256-$radius),(256-$radius),(2*$radius),(2*$radius))
    }
    $groove.StartCap = $groove.EndCap = [Drawing.Drawing2D.LineCap]::Round
    foreach ($angle in 0,180) {
        $g.DrawArc($groove,40,40,432,432,(197+$angle),53)
        $g.DrawArc($groove,60,60,392,392,(206+$angle),35)
        $g.DrawArc($groove,80,80,352,352,(210+$angle),18)
    }
    $g.FillEllipse($paper,113,113,286,286)
    $g.FillEllipse($ink,124,124,264,264)
    $g.TranslateTransform(256,256)
    $g.RotateTransform(-12)
    $notes.AddRectangle([Drawing.RectangleF]::new(-50,-82,141,38))
    foreach ($x in -50,64) {
        $notes.AddRectangle([Drawing.RectangleF]::new($x,-64,27,116))
        $notes.AddEllipse([Drawing.RectangleF]::new(($x-44),24,71,61))
    }
    $g.FillPath($pink,$notes)
    $canvas.Save($OutputPath,[Drawing.Imaging.ImageFormat]::Png)
} finally {
    foreach ($item in $notes,$rim,$groove,$fine,$ink,$pink,$paper,$g,$canvas) { $item.Dispose() }
}
