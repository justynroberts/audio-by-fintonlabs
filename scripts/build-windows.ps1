# Builds every plug-in and the installer on a Windows PC, and leaves one zip for each in windows-out. Publishes nothing.
#   powershell -ExecutionPolicy Bypass -File build-windows.ps1 [-Work C:\fintonlabs]
# Needs Git, CMake, Rust (MSVC) and Visual Studio 2022 with "Desktop development with C++" and "C++ Clang tools for Windows".
param([string]$Work = "$env:USERPROFILE\fintonlabs-build", [string]$Owner = "justynroberts")
$ErrorActionPreference = "Stop"
foreach ($t in "git", "cmake", "cargo") { if (-not (Get-Command $t -ErrorAction SilentlyContinue)) { throw "$t is not installed" } }
$out = Join-Path $Work "windows-out"; New-Item -ItemType Directory -Force $out | Out-Null
function Run { param([string]$Exe, [string[]]$With) & $Exe @With; if ($LASTEXITCODE -ne 0) { throw "$Exe $With failed" } }
function Source($repo) {
    $d = Join-Path $Work $repo
    if (Test-Path $d) { Run git @("-C", $d, "pull", "--ff-only", "--recurse-submodules") } else { Run git @("clone", "--recurse-submodules", "https://github.com/$Owner/$repo.git", $d) }
    return $d
}
function Pack($slug, $version, $folder, $names) { # tar, because Compress-Archive on older Windows writes paths other systems cannot read
    $zip = Join-Path $out "$slug-$version-windows.zip"; if (Test-Path $zip) { Remove-Item $zip }
    Run "$env:SystemRoot\System32\tar.exe" (@("-a", "-c", "-f", $zip, "-C", $folder) + $names); Write-Host "packed $zip"
}
$installer = Source "audio-by-fintonlabs" | Select-Object -Last 1
$list = Get-Content (Join-Path $installer "products.json") -Raw | ConvertFrom-Json
$static = "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded" # so nothing else has to be installed first
foreach ($p in $list.products) {
    $d = Source $p.id | Select-Object -Last 1; $slug = $p.name -replace " ", "-"
    if ($p.id -eq "lothlorien") {
        $env:RUSTFLAGS = "-C target-feature=+crt-static"
        Push-Location $d; try { Run cargo @("test", "--release"); Run cargo @("xtask", "bundle", "lothlorien", "--release") } finally { Pop-Location; $env:RUSTFLAGS = $null }
        Pack $slug $p.version (Join-Path $d "target\bundled") @("Lothlorien.vst3", "Lothlorien.clap"); continue
    }
    $built = Select-String -Path (Join-Path $d "CMakeLists.txt") -Pattern "VERSION ([0-9]+\.[0-9]+\.[0-9]+)" | Select-Object -First 1
    if ($built.Matches[0].Groups[1].Value -ne $p.version) { throw "$($p.name) source is $($built.Matches[0].Groups[1].Value), products.json says $($p.version)" }
    $more = @(); if ($p.id -eq "sawhenge") { $more = @("-T", "ClangCL", "-DSAWHENGE_INSTALL=OFF") } # its saw engine needs Clang to run at full speed
    if ($p.id -eq "struay") { $more = @("-DSTRUAY_DEV_SAMPLES=OFF") }
    $keep = $env:CommonProgramW6432; $env:CommonProgramW6432 = "$d\build-win\copied" # some builds copy their result to the shared plug-in folder; keep that inside the build
    Run cmake (@("-S", $d, "-B", "$d\build-win", "-A", "x64", $static, "-DCMAKE_POLICY_DEFAULT_CMP0091=NEW") + $more)
    $env:CommonProgramW6432 = $keep
    Run cmake @("--build", "$d\build-win", "--config", "Release", "--parallel")
    if ($p.id -ne "struay") { Run ctest @("--test-dir", "$d\build-win", "-C", "Release", "--output-on-failure") }
    $vst = Get-ChildItem "$d\build-win" -Recurse -Directory -Filter "$($p.name).vst3" | Where-Object { $_.FullName -match "\\Release\\VST3\\" } | Select-Object -First 1
    if (-not $vst) { throw "no VST3 for $($p.name)" }
    Pack $slug $p.version $vst.Parent.FullName @("$($p.name).vst3")
}
Run cmake @("-S", $installer, "-B", "$installer\build-win", "-A", "x64"); Run cmake @("--build", "$installer\build-win", "--config", "Release", "--target", "Installer", "--parallel")
Pack "Audio-by-Fintonlabs" $list.app.version "$installer\build-win\Installer_artefacts\Release" @("Audio by Fintonlabs.exe")
Write-Host "Done. Copy $out to the Mac and pass it to make-feed.py with --windows."
