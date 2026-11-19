# Compiles and runs the flow unit tests with MSVC and converts the visual check to PNG.
$ErrorActionPreference = "Stop"
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$obj = Join-Path $PSScriptRoot "obj"
New-Item -ItemType Directory -Force $obj | Out-Null

$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && cl /nologo /std:c++17 /EHsc /O2 /W3 `"$PSScriptRoot\flow_test.cpp`" /Fo`"$obj\\`" /Fe`"$obj\flow_test.exe`" >`"$obj\build.log`""
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { Get-Content "$obj\build.log"; throw "Test build failed." }

$bmp = Join-Path $obj "streak_demo.bmp"
& "$obj\flow_test.exe" $bmp
$failed = $LASTEXITCODE -ne 0
if (Test-Path $bmp) {
    Add-Type -AssemblyName System.Drawing
    $img = [System.Drawing.Image]::FromFile($bmp)
    $img.Save((Join-Path $obj "streak_demo.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $img.Dispose()
}
if ($failed) { throw "Tests failed." }
