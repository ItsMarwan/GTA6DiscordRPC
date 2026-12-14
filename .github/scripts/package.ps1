param(
    [Parameter(Mandatory = $true)] [string] $Version,
    [string] $Ref = "HEAD",
    [string] $OutDir = "dist"
)

# Builds the release downloads:
#   GTA6-Discord-Rich-Presence-Mod-<version>.zip         the mod for players (.asi, .ini, HOW-TO-INSTALL.txt, licenses)
#   GTA6-Discord-Rich-Presence-Mod-<version>.zip.sha256
#   GTA6-Discord-Rich-Presence-Mod-dev-build.zip         source code for developers (no .asi)
#   GTA6-Discord-Rich-Presence-Mod-dev-build.zip.sha256

$ErrorActionPreference = "Stop"

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$mod   = Join-Path $OutDir "GTA6-Discord-Rich-Presence-Mod-$Version.zip"
$dev   = Join-Path $OutDir "GTA6-Discord-Rich-Presence-Mod-dev-build.zip"
$stage = Join-Path $OutDir "stage"

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null

# Player zip
Copy-Item "build/Release/GTA6DiscordRPC.asi" $stage
Copy-Item "GTA6DiscordRPC.ini" $stage
Copy-Item "docs/HOW-TO-INSTALL.txt" (Join-Path $stage "HOW-TO-INSTALL.txt")
Copy-Item "LICENSE" (Join-Path $stage "LICENSE.txt")
Copy-Item "THIRD_PARTY_NOTICES.md" $stage
Copy-Item "vendor/ViceHook/LICENSE" (Join-Path $stage "LICENSE-ViceHook.txt")
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $mod -Force
Remove-Item -Recurse -Force $stage

# Dev-build zip: the tracked source at $Ref (code, CMake, vendored SDK, docs). No build output.
if (Test-Path $dev) { Remove-Item -Force $dev }
git archive --format=zip --prefix="GTA6DiscordRPC-source/" -o $dev $Ref
if ($LASTEXITCODE -ne 0) { throw "git archive failed" }

foreach ($zip in @($mod, $dev)) {
    $hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
    "$hash  $(Split-Path $zip -Leaf)" | Out-File -Encoding ascii "$zip.sha256"
}

Get-ChildItem $OutDir | Format-Table Name, Length -AutoSize
