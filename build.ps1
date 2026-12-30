# Builds the mod and the launcher into .\out
# Run it in an "x64 Native Tools" prompt of Visual Studio (C++ build tools).
$ErrorActionPreference = 'Stop'
$b = "$PSScriptRoot\build"; $o = "$PSScriptRoot\out\PMR-Quad-Views"
New-Item -ItemType Directory -Force $b, $o | Out-Null
Push-Location $b
try {
    cl /nologo /std:c17 /O2 /MT /W3 /wd4996 /wd4244 /c "$PSScriptRoot\src\pmr_vr_fix.c"; if ($LASTEXITCODE) { throw 'cl failed' }
    link /nologo /dll "/out:$o\openxr_loader.dll" /implib:openxr_loader.lib pmr_vr_fix.obj user32.lib gdi32.lib; if ($LASTEXITCODE) { throw 'link failed' }
} finally { Pop-Location }
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /optimize /codepage:65001 "/win32icon:$PSScriptRoot\launcher\symbol.ico" "/resource:$PSScriptRoot\launcher\symbol.png,logo.png" /r:System.Windows.Forms.dll /r:System.Drawing.dll "/out:$o\PMR Quad Views.exe" "$PSScriptRoot\launcher\Launcher.cs"; if ($LASTEXITCODE) { throw 'csc failed' }
Copy-Item "$PSScriptRoot\launcher\*.ini", "$PSScriptRoot\launcher\README.txt", "$PSScriptRoot\LICENSE", "$PSScriptRoot\LICENSE_vrpatch.txt" $o
"Done: $o"
