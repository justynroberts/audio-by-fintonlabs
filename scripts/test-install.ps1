# Runs the Windows installer for real on a throwaway machine (GitHub Actions). Do not run it on a PC you use: it installs a scheduled task.
#   test-install.ps1 <installer.exe built with a test key> <sign.exe> <seed file>
param([string]$App, [string]$Sign, [string]$Seed)
$ErrorActionPreference = "Stop"; $script:bad = 0
if (-not $env:GITHUB_ACTIONS) { throw "only for GitHub Actions" }
$w = Join-Path $env:RUNNER_TEMP "fl"; New-Item -ItemType Directory -Force $w | Out-Null
function Ok($name, $good) { if ($good) { Write-Host "ok    $name" } else { Write-Host "FAIL  $name"; $script:bad++ } }
function App([string]$with) { $p = Start-Process $App -ArgumentList $with -PassThru; if (-not $p.WaitForExit(90000)) { $p.Kill(); Write-Host "timed out: $with"; return 99 }; return $p.ExitCode }
function SignList($dir) { # the bytes must be exactly what was signed
    $sig = cmd /c "`"$Sign`" file `"$dir\updates.json`" < `"$Seed`""; if ($LASTEXITCODE -ne 0) { throw "signing failed" }; [IO.File]::WriteAllText("$dir\updates.json.sig2", $sig)
}
function Feed($dir, $version, $serial) {
    New-Item -ItemType Directory -Force "$dir\stage\Demo.vst3\Contents\x86_64-win", "$dir\stage\Demo.vst3\Contents\Resources" | Out-Null
    [IO.File]::WriteAllText("$dir\stage\Demo.vst3\Contents\x86_64-win\Demo.vst3", "module $version"); [IO.File]::WriteAllText("$dir\stage\Demo.clap", "clap $version")
    & "$env:SystemRoot\System32\tar.exe" -a -c -f "$dir\Demo.zip" -C "$dir\stage" Demo.vst3 Demo.clap; if ($LASTEXITCODE -ne 0) { throw "tar" }
    $h = (Get-FileHash "$dir\Demo.zip" -Algorithm SHA256).Hash.ToLower(); $n = (Get-Item "$dir\Demo.zip").Length
    $json = '{"schema":1,"serial":' + $serial + ',"app":{"id":"app","version":"1.0.0"},"products":[{"id":"demo","name":"Demo","version":"' + $version + '","blurb":"Test","windows":{"file":"Demo.zip","size":' + $n + ',"sha256":"' + $h + '","bundles":["Demo.vst3","Demo.clap"]}}]}'
    [IO.File]::WriteAllText("$dir\updates.json", $json); SignList $dir
}
Feed "$w\old" "1.0.0" 100; Feed "$w\new" "1.1.0" 200
$note = "Plug-Ins\VST3\Demo.vst3\Contents\Resources\fintonlabs-version.txt"
function Ver($root) { if (Test-Path "$w\$root\$note") { (Get-Content "$w\$root\$note" -Raw).Trim() } else { "none" } }

Ok "installs" ((App "--root $w\a --feed $w\old --install demo") -eq 0)
Ok "VST3 and CLAP are in place" (((Ver a) -eq "1.0.0") -and (Test-Path "$w\a\Plug-Ins\CLAP\Demo.clap"))
Ok "background update runs" ((App "--root $w\a --feed $w\new --update") -eq 0)
Ok "and moves both formats on" (((Ver a) -eq "1.1.0") -and ((Get-Content "$w\a\Plug-Ins\CLAP\Demo.clap" -Raw) -eq "clap 1.1.0"))
Ok "refuses an older list" ((App "--root $w\a --feed $w\old --install demo") -ne 0)
Ok "and leaves the plug-in alone" ((Ver a) -eq "1.1.0")
Copy-Item "$w\new" "$w\f1" -Recurse; [IO.File]::WriteAllText("$w\f1\updates.json", [IO.File]::ReadAllText("$w\f1\updates.json").Replace("1.1.0", "9.1.0"))
Ok "refuses an edited list" (((App "--root $w\b --feed $w\f1 --install demo") -ne 0) -and ((Ver b) -eq "none"))
Copy-Item "$w\new" "$w\f2" -Recurse; $b = [IO.File]::ReadAllBytes("$w\f2\Demo.zip"); $b[60] = $b[60] -bxor 255; [IO.File]::WriteAllBytes("$w\f2\Demo.zip", $b)
Ok "refuses a changed download" (((App "--root $w\b --feed $w\f2 --install demo") -ne 0) -and ((Ver b) -eq "none"))
$open = [IO.File]::Open("$w\a\Plug-Ins\VST3\Demo.vst3\Contents\x86_64-win\Demo.vst3", "Open", "Read", "Read") # as a music program would hold it
Feed "$w\next" "1.2.0" 300
Ok "a plug-in in use is not replaced" (((App "--root $w\a --feed $w\next --update") -ne 0) -and ((Ver a) -eq "1.1.0"))
$open.Close(); Ok "and is replaced once it is free" (((App "--root $w\a --feed $w\next --update") -eq 0) -and ((Ver a) -eq "1.2.0"))

# for real: into Program Files, with the scheduled task
Ok "installs into the real folder" ((App "--feed $w\old --install demo") -eq 0)
$real = "$env:CommonProgramFiles\VST3\Demo.vst3\Contents\Resources\fintonlabs-version.txt"; Ok "where music software looks" (Test-Path $real)
Ok "switches automatic updates on" ((App "--enable") -eq 0)
$home_ = "$env:ProgramFiles\Fintonlabs\Audio by Fintonlabs.exe"; Ok "keeps its own copy in Program Files" (Test-Path $home_)
Ok "has a Start menu entry" (Test-Path "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\Audio by Fintonlabs.lnk")
$t = Get-ScheduledTask -TaskName "Fintonlabs audio updates" -ErrorAction SilentlyContinue; if ($t) { Write-Host "task: $($t.Actions[0].Execute) | $($t.Actions[0].Arguments) | $($t.Principal.RunLevel) | $($t.Triggers[0].Repetition.Interval)" }
Ok "Windows will run that copy" ($t -and ($t.Actions[0].Execute.Trim('"') -eq $home_) -and ($t.Actions[0].Arguments -eq "--update"))
if ($t) {
    $log = "$env:APPDATA\Fintonlabs\updates.log"; $before = if (Test-Path $log) { (Get-Item $log).Length } else { 0 }
    Start-ScheduledTask -TaskName "Fintonlabs audio updates"; Start-Sleep 20; $i = Get-ScheduledTaskInfo -TaskName "Fintonlabs audio updates"; Write-Host "task result $($i.LastTaskResult), last run $($i.LastRunTime)"
    Ok "and the task really starts it" ($i.LastRunTime -gt (Get-Date).AddMinutes(-5) -and $i.LastTaskResult -in 0, 1) # 1: the test key does not match the public list, which is the right answer
}
Ok "switches them off again" (((App "--disable") -eq 0) -and -not (Get-ScheduledTask -TaskName "Fintonlabs audio updates" -ErrorAction SilentlyContinue))
Ok "draws its window" (((App "--root $w\s --feed $w\old --snapshot $w\window.png") -eq 0) -and (Test-Path "$w\window.png"))
if ($script:bad) { throw "$($script:bad) failed" }; Write-Host "all Windows installer tests passed"
