param([Parameter(Mandatory=$true)][ValidateSet('Build','BuildInstall','Install','Start','Uninstall')][string]$Action)
$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$GameExe = 'TheComplexExpedition-Win64-Shipping.exe'
$ExpectedGameHash = '5B602B4E8829782D728555D6E874D26B2E4CC6D852683215D69BA11B8ABFDF2A'
$InstallRecord = Join-Path $Root 'installed-path.txt'
$ManifestName = 'ComplexVR-Standalone-Alpha3j.install.json'
$OldManifestNames = @('ComplexVR-Standalone-Alpha2.install.json','ComplexVR-Standalone-Alpha2b.install.json','ComplexVR-Standalone-Alpha2c.install.json','ComplexVR-Standalone-Alpha2d.install.json','ComplexVR-Standalone-Alpha3.install.json','ComplexVR-Standalone-Alpha3b.install.json','ComplexVR-Standalone-Alpha3c.install.json','ComplexVR-Standalone-Alpha3d.install.json','ComplexVR-Standalone-Alpha3e.install.json','ComplexVR-Standalone-Alpha3f.install.json','ComplexVR-Standalone-Alpha3g.install.json','ComplexVR-Standalone-Alpha3h.install.json','ComplexVR-Standalone-Alpha3i.install.json')
$LaunchLog = Join-Path $Root 'Alpha3j_launcher.log'
$Files = @('dxgi.dll','openvr_api.dll')
$SDK = Join-Path $Root 'deps\openvr-2.12.14'
$Build = Join-Path $Root 'build-x64'
$Output = Join-Path $Build 'Release'
function Hash-File([string]$Path) { (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash }
function Require-Closed {
    if (Get-Process -Name 'TheComplexExpedition-Win64-Shipping','TheComplexExpedition' -ErrorAction SilentlyContinue) {
        throw 'Close the game completely before installing or removing the mod.'
    }
}
function Get-GameFolder {
    $candidate = ''
    if (Test-Path -LiteralPath $InstallRecord) { $candidate = (Get-Content -LiteralPath $InstallRecord -Raw).Trim() }
    if ($candidate -and (Test-Path -LiteralPath (Join-Path $candidate $GameExe) -PathType Leaf)) {
        Write-Host "Previously selected game folder: $candidate"
        $answer = Read-Host 'Use this folder? [Y/n]'
        if ($answer -notmatch '^[nN]') { return $candidate }
    }
    Write-Host 'Steam > Library > The Complex: Expedition > Manage > Browse local files.'
    Write-Host 'Paste the Win64 folder that contains TheComplexExpedition-Win64-Shipping.exe (or the full path to the EXE).'
    $candidate = (Read-Host 'Game folder').Trim().Trim('"')
    if (-not $candidate) { throw 'No game folder specified.' }
    if (Test-Path -LiteralPath $candidate -PathType Leaf) { $candidate = Split-Path -Parent $candidate }
    $candidate = (Resolve-Path -LiteralPath $candidate).Path
    if (-not (Test-Path -LiteralPath (Join-Path $candidate $GameExe) -PathType Leaf)) { throw 'The game shipping EXE was not found in that folder.' }
    return $candidate
}
function Build-Mod {
    if (-not (Get-Command cmake.exe -ErrorAction SilentlyContinue)) { throw 'Install CMake and add it to PATH (CMake 4.2+ for Visual Studio 2026).' }
    if (-not (Test-Path -LiteralPath (Join-Path $SDK 'headers\openvr.h')) -or -not (Test-Path -LiteralPath (Join-Path $SDK 'bin\win64\openvr_api.dll'))) {
        $deps = Join-Path $Root 'deps'; New-Item -ItemType Directory -Path $deps -Force | Out-Null
        $zip = Join-Path $deps 'openvr-v2.12.14.zip'
        Write-Host 'Downloading pinned Valve OpenVR SDK v2.12.14 from GitHub...'
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/ValveSoftware/openvr/archive/refs/tags/v2.12.14.zip' -OutFile $zip
        Expand-Archive -LiteralPath $zip -DestinationPath $deps -Force
    }
    if (-not (Test-Path -LiteralPath (Join-Path $SDK 'headers\openvr.h')) -or -not (Test-Path -LiteralPath (Join-Path $SDK 'bin\win64\openvr_api.dll'))) { throw 'OpenVR SDK extraction failed.' }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio 2026 or 2022 with Desktop development with C++ and the Windows SDK.' }
    $instances = @(& $vswhere -all -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json | ConvertFrom-Json)
    $help = (& cmake.exe --help | Out-String)
    $generator = $null
    if (($instances | Where-Object { $_.installationVersion -like '18.*' }) -and $help.Contains('Visual Studio 18 2026')) { $generator = 'Visual Studio 18 2026' }
    elseif (($instances | Where-Object { $_.installationVersion -like '17.*' }) -and $help.Contains('Visual Studio 17 2022')) { $generator = 'Visual Studio 17 2022' }
    if (-not $generator) { throw 'No supported Visual Studio C++ installation detected. VS2026 requires CMake 4.2 or newer.' }
    Write-Host "Building with $generator, x64, Release..."
    & cmake.exe -S $Root -B $Build -G $generator -A x64 "-DOPENVR_SDK=$SDK"
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed. If changing VS versions, remove the generated build-x64 folder and retry.' }
    & cmake.exe --build $Build --config Release --parallel
    if ($LASTEXITCODE -ne 0) { throw 'Compilation failed; no game files were modified.' }
    foreach ($name in $Files) { if (-not (Test-Path -LiteralPath (Join-Path $Output $name) -PathType Leaf)) { throw "Build output missing: $name" } }
    Write-Host "Built DLLs: $Output"
}
function Install-Mod {
    Require-Closed
    foreach ($name in $Files) { if (-not (Test-Path -LiteralPath (Join-Path $Output $name) -PathType Leaf)) { throw 'Run BUILD_ONLY.cmd or BUILD_AND_INSTALL.cmd first.' } }
    $folder = Get-GameFolder
    $gameHash = Hash-File (Join-Path $folder $GameExe)
    if ($gameHash -ne $ExpectedGameHash) {
        Write-Warning 'This EXE differs from the uploaded build. Exact-build hooks will be disabled, but compatibility is untested.'
        if ((Read-Host 'Install on this different build anyway? [y/N]') -ne 'y') { throw 'Installation cancelled.' }
    }
    $manifest = Join-Path $folder $ManifestName
    foreach ($old in $OldManifestNames) { if (Test-Path -LiteralPath (Join-Path $folder $old)) { throw 'An older mod is installed. Run UNINSTALL.cmd from its original package first.' } }
    if (Test-Path -LiteralPath $manifest) { throw 'Alpha 3j is already installed or has a leftover manifest. Run UNINSTALL.cmd first.' }
    foreach ($name in $Files) { if (Test-Path -LiteralPath (Join-Path $folder $name)) { throw "Existing file: $name. Refusing to overwrite it. Remove the previous mod through its own uninstaller before retrying." } }
    $installed = @(); $recordWritten = $false
    try {
        foreach ($name in $Files) {
            $src = Join-Path $Output $name; $dst = Join-Path $folder $name
            # File.Copy overwrite=false prevents replacing any file created after the initial checks.
            [IO.File]::Copy($src,$dst,$false)
            $installed += [pscustomobject]@{Name=$name; SHA256=(Hash-File $dst)}
        }
        $json = [pscustomobject]@{Version='Alpha3j';GameSHA256=$gameHash;Files=$installed} | ConvertTo-Json -Depth 5
        [IO.File]::WriteAllText($manifest,$json); $recordWritten = $true
        Set-Content -LiteralPath $InstallRecord -Value $folder -Encoding UTF8
    } catch {
        foreach ($entry in $installed) {
            $p = Join-Path $folder $entry.Name
            if ((Test-Path -LiteralPath $p -PathType Leaf) -and ((Hash-File $p) -eq $entry.SHA256)) { Remove-Item -LiteralPath $p }
        }
        if ($recordWritten -and (Test-Path -LiteralPath $manifest)) { Remove-Item -LiteralPath $manifest }
        throw
    }
    Write-Host 'Installed Alpha 3j. No original game files replaced. Run START_VR.cmd; OpenVR starts automatically even before frame capture is ready.'
}
function Remove-Mod {
    Require-Closed
    $folder = Get-GameFolder; $manifest = Join-Path $folder $ManifestName
    if (-not (Test-Path -LiteralPath $manifest -PathType Leaf)) { throw 'No Alpha 3j installation manifest found. Nothing removed.' }
    $record = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
    if ($record.Version -ne 'Alpha3j' -or @($record.Files).Count -ne $Files.Count) { throw 'Unexpected manifest format. Nothing removed.' }
    foreach ($name in $Files) {
        $entry = @($record.Files | Where-Object { $_.Name -eq $name })
        if ($entry.Count -ne 1) { throw 'Unexpected manifest file names. Nothing removed.' }
        $p = Join-Path $folder $name
        if ((Test-Path -LiteralPath $p) -and ((Hash-File $p) -ne $entry[0].SHA256)) { throw "File changed: $name. Nothing removed; inspect it manually." }
    }
    foreach ($name in $Files) { $p = Join-Path $folder $name; if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p } }
    Remove-Item -LiteralPath $manifest
    if (Test-Path -LiteralPath $InstallRecord) { Remove-Item -LiteralPath $InstallRecord }
    Write-Host 'Standalone Alpha 3j removed. Game files untouched.'
}
function Write-Launch([string]$Message) {
    $line = "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff') $Message"
    Write-Host $line
    Add-Content -LiteralPath $LaunchLog -Value $line -Encoding UTF8
}
function Start-Mod {
    Require-Closed
    Set-Content -LiteralPath $LaunchLog -Value 'Alpha 3j launcher diagnostics' -Encoding UTF8
    $folder = Get-GameFolder
    $manifest = Join-Path $folder $ManifestName
    if (-not (Test-Path -LiteralPath $manifest -PathType Leaf)) { throw 'Install Alpha 3j first with BUILD_AND_INSTALL.cmd.' }
    $record = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
    if ($record.Version -ne 'Alpha3j' -or @($record.Files).Count -ne $Files.Count) { throw 'Invalid Alpha 3j manifest.' }
    foreach ($name in $Files) {
        $entry = @($record.Files | Where-Object { $_.Name -eq $name })
        $file = Join-Path $folder $name
        if ($entry.Count -ne 1 -or -not (Test-Path -LiteralPath $file -PathType Leaf) -or (Hash-File $file) -ne $entry[0].SHA256) { throw "Missing or changed mod DLL: $name. Reinstall Alpha 3j." }
        Write-Launch "Verified $name at $file"
    }
    if (Get-Process -Name 'UEVRInjector','UEVR' -ErrorAction SilentlyContinue) { throw 'Close UEVR before starting this test.' }
    if (-not (Get-Process -Name 'steam' -ErrorAction SilentlyContinue)) { throw 'Open Steam and sign in to the account that owns the game, then run START_VR.cmd again.' }
    if (-not (Get-Process -Name 'vrserver' -ErrorAction SilentlyContinue)) {
        Write-Launch 'Requesting SteamVR startup.'
        Start-Process 'steam://rungameid/250820'
    }
    $deadline = (Get-Date).AddSeconds(45)
    while ((Get-Date) -lt $deadline) {
        if ((Get-Process -Name 'vrserver' -ErrorAction SilentlyContinue) -and (Get-Process -Name 'vrcompositor' -ErrorAction SilentlyContinue)) { break }
        Start-Sleep -Milliseconds 500
    }
    if ((Get-Process -Name 'vrserver' -ErrorAction SilentlyContinue) -and (Get-Process -Name 'vrcompositor' -ErrorAction SilentlyContinue)) { Write-Launch 'SteamVR server and compositor processes detected. Headset connection not yet verified.' }
    else { Write-Launch 'WARNING: SteamVR processes not both detected. Ensure the headset is connected; mod will retry runtime initialization.' }
    $exe = Join-Path $folder $GameExe
    # Native stereo is requested from the engine, not synthesized from a mono frame.
    # Keep -nohmd ONLY on mono fallback: it may skip native stereo initialization.
    if ($env:COMPLEXVR_STEREO -ne '0') { $env:COMPLEXVR_STEREO = '1' }
    if ($env:COMPLEXVR_HIGH -eq '1') { $stereoWidth=2880; $stereoHeight=1600 }
    else { $stereoWidth=2160; $stereoHeight=1200 }
    if (-not $env:COMPLEXVR_VIEW_SCALE) { $env:COMPLEXVR_VIEW_SCALE = '1.20' }
    if (-not $env:COMPLEXVR_VIEW_LIMIT) { $env:COMPLEXVR_VIEW_LIMIT = '1.35' }
    if ($env:COMPLEXVR_MOUSE_VISIBLE -ne '0') { $env:COMPLEXVR_MOUSE_VISIBLE = '1' }
    if ((Hash-File $exe) -eq $ExpectedGameHash -and $env:COMPLEXVR_SENDINPUT -ne '1') { $env:COMPLEXVR_RAW_INPUT = '1' }
    else { $env:COMPLEXVR_RAW_INPUT = '0' }
    Write-Launch "Head look raw input=$env:COMPLEXVR_RAW_INPUT visible cursor allowed=$env:COMPLEXVR_MOUSE_VISIBLE view scale=$env:COMPLEXVR_VIEW_SCALE source reserve=$env:COMPLEXVR_VIEW_LIMIT"
    if ($env:COMPLEXVR_STEREO -eq '1') {
        $perEye = [int]($stereoWidth / 2)
        # Verified stereo-emulation CVars exist in the uploaded game. These
        # are process-only config overrides; no saved config files are edited.
        # Engine fallback horizontal FOV, based on the requested tangent scale.
        # This setting is process-only and may be ignored by the game. The native
        # projection hook, if observed, supersedes it with the HMD frustum.
        $comfortScale = 1.0
        $parsedScale = 0.0
        if ([double]::TryParse($env:COMPLEXVR_VIEW_LIMIT,[Globalization.NumberStyles]::Float,[Globalization.CultureInfo]::InvariantCulture,[ref]$parsedScale) -and -not [double]::IsNaN($parsedScale) -and -not [double]::IsInfinity($parsedScale)) {
            $comfortScale = [Math]::Max(1.0,[Math]::Min(1.35,$parsedScale))
        }
        $sourceFov = [int][Math]::Round(2.0 * [Math]::Atan([Math]::Tan(55.0 * [Math]::PI / 180.0) * $comfortScale) * 180.0 / [Math]::PI)
        Write-Launch "Requested UE initial horizontal FOV=$sourceFov deg; native calibrated stereo required; zero-depth=$env:COMPLEXVR_ZERO_DEPTH"
        $stereoCvars = "-ini:Engine:[SystemSettings]:r.StereoEmulationWidth=$perEye,[SystemSettings]:r.StereoEmulationHeight=$stereoHeight,[SystemSettings]:r.StereoEmulationFOV=$sourceFov,[SystemSettings]:r.StereoEmulationViews=2"
        # Source projection stays fixed during each session. Remove bodycam/post-process
        # materials by default, because they can warp the rendered image.
        # Original effects launcher restores game defaults. Process-only.
        if ($env:COMPLEXVR_ORIGINAL_EFFECTS -ne '1') {
            $stereoCvars += ',[SystemSettings]:r.MotionBlurQuality=0,[SystemSettings]:r.SceneColorFringeQuality=0,[SystemSettings]:r.DepthOfFieldQuality=0,[SystemSettings]:r.DefaultFeature.MotionBlur=0,[SystemSettings]:r.DefaultFeature.LensFlare=0,[SystemSettings]:r.LensFlareQuality=0'
            if ($env:COMPLEXVR_KEEP_MATERIALS -ne '1') { $stereoCvars += ',[SystemSettings]:r.PostProcessing.DisableMaterials=1' }
        }
        # Limit game-to-render-thread lead to improve Present/pose matching.
        # Can cost FPS. The original submission fallback also restores lag.
        if ($env:COMPLEXVR_LEGACY_POSE -ne '1' -and $env:COMPLEXVR_KEEP_THREAD_LAG -ne '1') {
            $stereoCvars += ',[SystemSettings]:r.OneFrameThreadLag=0'
        }
        Write-Launch "Fixed source projection; view scale=$env:COMPLEXVR_VIEW_SCALE source reserve=$env:COMPLEXVR_VIEW_LIMIT; original effects=$env:COMPLEXVR_ORIGINAL_EFFECTS keep materials=$env:COMPLEXVR_KEEP_MATERIALS legacy pose=$env:COMPLEXVR_LEGACY_POSE keep thread lag=$env:COMPLEXVR_KEEP_THREAD_LAG; baseline=$env:COMPLEXVR_DEPTH; zero-depth=$env:COMPLEXVR_ZERO_DEPTH"
        $stereoIpd = '-ini:Game:[/Script/EngineSettings.GeneralProjectSettings]:EyeOffsetForFakeStereoRenderingDevice=0.032'
        $launchArgs = "-dx11 -emulatestereo -ForceRes -windowed -ResX=$stereoWidth -ResY=$stereoHeight $stereoCvars $stereoIpd"
        # Never apply exact-build RVAs on a different executable.
        if ((Hash-File $exe) -eq $ExpectedGameHash -and $env:COMPLEXVR_NO_NATIVE_PROJECTION -ne '1') { $env:COMPLEXVR_NATIVE_PROJECTION = '1' }
        else { $env:COMPLEXVR_NATIVE_PROJECTION = '0' }
        if ($env:COMPLEXVR_NATIVE_PROJECTION -eq '1' -and $env:COMPLEXVR_LEGACY_HEAD -ne '1' -and $env:COMPLEXVR_SENDINPUT -ne '1') { $env:COMPLEXVR_NATIVE_VIEW = '1' }
        else { $env:COMPLEXVR_NATIVE_VIEW = '0' }
        Write-Launch "Exact-build UE projection hook=$env:COMPLEXVR_NATIVE_PROJECTION native render-camera hook=$env:COMPLEXVR_NATIVE_VIEW"
        Write-Launch 'Native SBS experiment. Load a level, verify TWO complete side-by-side views on monitor (F12 saves the source), then press F6 to enable headset submission. Do not confirm a flat frame.'
    } else {
        $env:COMPLEXVR_NATIVE_PROJECTION = '0'
        $env:COMPLEXVR_NATIVE_VIEW = '0'
        $launchArgs = '-dx11 -nohmd -windowed -ResX=1920 -ResY=1080'
        Write-Launch 'Centered mono fallback; automatically submits aligned per-eye textures.'
    }
    foreach ($part in @('source','left','right')) {
        $screenLog = Join-Path $env:TEMP ("ComplexVR_Alpha3j_" + $part + '.bmp')
        if (Test-Path -LiteralPath $screenLog) { Remove-Item -LiteralPath $screenLog }
    }
    $runtimeLog = Join-Path $env:TEMP 'TheComplexExpeditionVR_Alpha3j.log'
    if (Test-Path -LiteralPath $runtimeLog) { Remove-Item -LiteralPath $runtimeLog }
    Write-Launch "Direct game executable: $exe"
    Write-Launch "Arguments: $launchArgs"
    Write-Launch 'Starting game with normal Steam licensing; no license changes.'
    if ($env:COMPLEXVR_MANUAL -ne '1') { $env:COMPLEXVR_MANUAL = '0' }
    $proc = Start-Process -FilePath $exe -WorkingDirectory $folder -ArgumentList $launchArgs -PassThru
    Write-Launch "Initial PID=$($proc.Id). Manual-only mode=$env:COMPLEXVR_MANUAL (0=auto, 1=manual). F8 toggles VR when the game is focused."
    $end = (Get-Date).AddSeconds(60)
    $seen = @{}
    $seenProcesses = @{}
    $proxyFound = $false
    $runtimeFound = $false
    while ((Get-Date) -lt $end) {
        $games = @(Get-Process -Name 'TheComplexExpedition-Win64-Shipping' -ErrorAction SilentlyContinue)
        foreach ($game in $games) {
            if (-not $seenProcesses.ContainsKey($game.Id)) {
                $seenProcesses[$game.Id] = $true
                Write-Launch "Game PID=$($game.Id)"
            }
            try {
                $modules = @($game.Modules | Where-Object { $_.ModuleName -in @('dxgi.dll','d3d11.dll','d3d12.dll','openvr_api.dll') })
                foreach ($m in $modules) {
                    $key = "$($game.Id):$($m.FileName)"
                    if (-not $seen.ContainsKey($key)) { $seen[$key] = $true; Write-Launch "Loaded module: $($m.FileName)" }
                    if ($m.FileName -ieq (Join-Path $folder 'dxgi.dll')) { $proxyFound = $true }
                    if ($m.ModuleName -ieq 'openvr_api.dll') { $runtimeFound = $true }
                }
            } catch {
                if (-not $seen.ContainsKey('moduleError')) { $seen['moduleError'] = $true; Write-Launch "Cannot inspect modules: $($_.Exception.Message)" }
            }
        }
        if (Test-Path -LiteralPath $runtimeLog) {
            if (Select-String -LiteralPath $runtimeLog -Pattern 'First successful (SBS|CENTERED MONO) Submit L=0 R=0' -Quiet -ErrorAction SilentlyContinue) { Write-Launch 'First successful OpenVR submission recorded.'; break }
        }
        Start-Sleep -Seconds 2
    }
    Write-Launch "Observed local DXGI proxy=$proxyFound OpenVR DLL=$runtimeFound Runtime log=$(Test-Path -LiteralPath $runtimeLog)"
    if (-not $proxyFound -and -not (Test-Path -LiteralPath $runtimeLog)) { Write-Launch 'No proxy activity observed. The loader may have bypassed the local DXGI DLL, or the game did not start.' }
    if (Test-Path -LiteralPath $runtimeLog) {
        $copy = Join-Path $Root 'TheComplexExpeditionVR_Alpha3j.log'
        Copy-Item -LiteralPath $runtimeLog -Destination $copy -Force -ErrorAction SilentlyContinue
        Write-Launch "Runtime log: $runtimeLog (also copied to package if readable)."
        $tail = @(Get-Content -LiteralPath $runtimeLog -Tail 30 -ErrorAction SilentlyContinue)
        foreach ($line in $tail) { Write-Launch "RUNTIME: $line" }
    }
    Write-Launch 'Stereo: F6 only after verifying two complete side-by-side views; F12 saves source. If missing or misaligned, run COLLECT_LOGS.cmd and send both logs and all F12 screenshots. START_VR_MONO.cmd is the fallback.' 
}

try {
    switch ($Action) {
        'Build' { Build-Mod }
        'BuildInstall' { Build-Mod; Install-Mod }
        'Install' { Install-Mod }
        'Start' { Start-Mod }
        'Uninstall' { Remove-Mod }
    }
} catch { Write-Host "ERROR: $($_.Exception.Message)" -ForegroundColor Red; if ($Action -eq 'Start') { Add-Content -LiteralPath $LaunchLog -Value "ERROR: $($_.Exception.Message)" -Encoding UTF8 -ErrorAction SilentlyContinue }; exit 1 }
exit 0
