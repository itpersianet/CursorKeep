$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$src = Join-Path $root "src"
$dist = Join-Path $root "dist"
$wix = Join-Path $root "tools\wix"
New-Item -ItemType Directory -Force -Path $dist | Out-Null
if (-not (Test-Path (Join-Path $wix "candle.exe"))) {
    $zip = Join-Path $env:TEMP "wix311-binaries.zip"
    Invoke-WebRequest -Uri "https://github.com/wixtoolset/wix3/releases/download/wix3112rtm/wix311-binaries.zip" -OutFile $zip
    New-Item -ItemType Directory -Force -Path $wix | Out-Null
    Expand-Archive -Path $zip -DestinationPath $wix -Force
}
$vcvars = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cmd /c "call `"$vcvars`" >nul && cd /d `"$src`" && rc /nologo /fo keep.res keep.rc && cl /nologo /O2 /EHsc /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /Fe:`"$dist\CursorKeep.exe`" keep.cpp miniz.c miniz_tdef.c miniz_tinfl.c miniz_zip.c keep.res /link /SUBSYSTEM:WINDOWS bcrypt.lib shell32.lib comctl32.lib ole32.lib user32.lib gdi32.lib advapi32.lib comdlg32.lib dwmapi.lib && `"$dist\CursorKeep.exe`" --self-test"
$log = Get-Content "$env:TEMP\cursorkeep-selftest.txt" -Raw
if ($log -notmatch "OK") { throw "self-test failed: $log" }
Copy-Item "$dist\CursorKeep.exe" "$src\CursorKeep.exe" -Force
Push-Location $src
& "$wix\candle.exe" -nologo -arch x64 -ext "$wix\WixUIExtension.dll" -out "$dist\Product.wixobj" Product.wxs
if ($LASTEXITCODE -ne 0) { Pop-Location; throw "candle failed: $LASTEXITCODE" }
& "$wix\light.exe" -nologo -ext "$wix\WixUIExtension.dll" -out "$dist\CursorKeep-1.4.1.msi" "$dist\Product.wixobj"
$code = $LASTEXITCODE
Pop-Location
Remove-Item "$src\CursorKeep.exe" -Force
if ($code -ne 0) { throw "light failed: $code" }
Write-Output "built $dist\CursorKeep-1.4.1.msi"
