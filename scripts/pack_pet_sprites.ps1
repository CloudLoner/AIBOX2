# Crop and pack 12 kawaii Pudding Cat sprites (136x108 RGB565) into dist/pet-pack/ and ui_pet_sprites.c
Add-Type -AssemblyName System.Drawing

$artDir = "C:\Users\xuliy\.gemini\antigravity\brain\4cd23bad-3a2b-45c6-8f5a-3d8162b9ff7f"
$s1 = Join-Path $artDir "kawaii_cat_expression_sheet_320x240_1797154245773.jpg"
$s2 = Join-Path $artDir "pudding_kitten_2x2_grid_1797154415478.jpg"
$s3 = Join-Path $artDir "pudding_kitten_expressions_grid_1797154417462.jpg"

$outPack = "d:\Workspace\AIBOX\desk-companion\dist\pet-pack"
New-Item -ItemType Directory -Force -Path $outPack | Out-Null
$tmpRaw = "d:\Workspace\AIBOX\desk-companion\assets\pet_raw"
New-Item -ItemType Directory -Force -Path $tmpRaw | Out-Null

# Each entry: slot, name, source, rx, ry, rw, rh (normalized crop box inside card, excluding borders & text)
$specs = @(
    @(0,  "coding_1",  $s1, 0.13, 0.17, 0.33, 0.31),
    @(1,  "coding_2",  $s2, 0.06, 0.06, 0.40, 0.40),
    @(2,  "coding_3",  $s2, 0.54, 0.06, 0.40, 0.40),
    @(3,  "idle_1",    $s2, 0.54, 0.54, 0.40, 0.40),
    @(4,  "idle_2",    $s1, 0.54, 0.17, 0.33, 0.31),
    @(5,  "idle_3",    $s3, 0.10, 0.10, 0.36, 0.36),
    @(6,  "hot_1",     $s1, 0.13, 0.61, 0.33, 0.31),
    @(7,  "ai_1",      $s2, 0.06, 0.54, 0.40, 0.40),
    @(8,  "offwork_1", $s3, 0.10, 0.54, 0.36, 0.36),
    @(9,  "offwork_2", $s3, 0.54, 0.54, 0.36, 0.36),
    @(10, "happy_1",   $s1, 0.54, 0.61, 0.33, 0.31),
    @(11, "dizzy_1",   $s3, 0.54, 0.10, 0.36, 0.36)
)

$W = 220
$H = 192

foreach ($sp in $specs) {
    $idx = $sp[0]; $name = $sp[1]; $srcPath = $sp[2]
    $rx = $sp[3]; $ry = $sp[4]; $rw = $sp[5]; $rh = $sp[6]

    $src = [System.Drawing.Bitmap]::FromFile($srcPath)
    $cx = [int]($src.Width  * $rx)
    $cy = [int]($src.Height * $ry)
    $cw = [int]($src.Width  * $rw)
    $ch = [int]($src.Height * $rh)

    $dst = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $g = [System.Drawing.Graphics]::FromImage($dst)
    $g.Clear([System.Drawing.Color]::White)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

    # Fit crop proportionally centered inside W x H
    $scale = [Math]::Min($W / [double]$cw, $H / [double]$ch)
    $dw = [int][Math]::Round($cw * $scale)
    $dh = [int][Math]::Round($ch * $scale)
    $dx = [int](($W - $dw) / 2)
    $dy = [int](($H - $dh) / 2)

    $srcRect = New-Object System.Drawing.Rectangle($cx, $cy, $cw, $ch)
    $dstRect = New-Object System.Drawing.Rectangle($dx, $dy, $dw, $dh)
    $g.DrawImage($src, $dstRect, $srcRect, [System.Drawing.GraphicsUnit]::Pixel)
    $g.Dispose()
    $src.Dispose()

    $pngFile = Join-Path $outPack ("{0:D2}_{1}.png" -f $idx, $name)
    $dst.Save($pngFile, [System.Drawing.Imaging.ImageFormat]::Png)

    # Export raw little-endian RGB565
    $rawBytes = New-Object byte[] ($W * $H * 2)
    $off = 0
    for ($y = 0; $y -lt $H; $y++) {
        for ($x = 0; $x -lt $W; $x++) {
            $c = $dst.GetPixel($x, $y)
            # Snap near-white / pale-sky card background cleanly to pure white 0xFFFF
            if (($c.R -ge 245 -and $c.G -ge 245 -and $c.B -ge 245) -or
                ($c.R -ge 232 -and $c.G -ge 238 -and $c.B -ge 246 -and ($c.B - $c.R) -le 18)) {
                $v = 0xFFFF
            } else {
                $v = (($c.R -band 0xF8) -shl 8) -bor (($c.G -band 0xFC) -shl 3) -bor ($c.B -shr 3)
            }
            $rawBytes[$off++] = [byte]($v -band 0xFF)
            $rawBytes[$off++] = [byte](($v -shr 8) -band 0xFF)
        }
    }
    $dst.Dispose()
    $binFile = Join-Path $tmpRaw ("{0:D2}_{1}.rgb565" -f $idx, $name)
    [System.IO.File]::WriteAllBytes($binFile, $rawBytes)
}

Write-Output "Cropped 12 PNGs -> $outPack and RGB565 -> $tmpRaw"

# Pack all 12 RGB565 files into zlib-compressed C asset
$py = "d:\Workspace\AIBOX\deps\espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe"
@'
import glob, os, zlib

raw_dir = r"d:\Workspace\AIBOX\desk-companion\assets\pet_raw"
files = sorted(glob.glob(os.path.join(raw_dir, "*.rgb565")))
assert len(files) == 12, f"Expected 12 rgb565 files, got {len(files)}"

out_c = r"d:\Workspace\AIBOX\firmware\base\components\ui\ui_pet_sprites.c"
lines = [
    '#include "ui_pet_sprites.h"\n',
    '#include <stddef.h>\n\n',
]

total_z = 0
entries = []
for i, fp in enumerate(files):
    raw = open(fp, "rb").read()
    z = zlib.compress(raw, 9)
    total_z += len(z)
    name = os.path.splitext(os.path.basename(fp))[0]
    arr_name = f"s_pet_z_{i:02d}"
    lines.append(f"/* slot {i}: {name} ({len(z)} bytes zlib -> {len(raw)} bytes RGB565) */\n")
    lines.append(f"static const uint8_t {arr_name}[] = {{\n")
    for off in range(0, len(z), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in z[off:off+16]) + ",\n")
    lines.append("};\n\n")
    entries.append((arr_name, len(z)))

lines.append("const pet_sprite_z_t g_pet_builtin_sprites[PET_SPRITE_CNT] = {\n")
for arr_name, sz in entries:
    lines.append(f"    {{ {arr_name}, {sz} }},\n")
lines.append("};\n")

with open(out_c, "w", encoding="utf-8") as f:
    f.write("".join(lines))

print(f"Generated {out_c}: 12 sprites, total zlib={total_z/1024:.1f} KB")
'@ | & $py -
