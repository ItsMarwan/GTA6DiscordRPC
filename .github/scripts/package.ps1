param(
    [Parameter(Mandatory = $true)] [string] $Version,
    [string] $OutDir = "dist"
)

# Builds the release downloads from build/Release:
#   GTA6-Discord-Rich-Presence-Mod-<version>.zip                  (everything, with HOW-TO-INSTALL.txt)
#   GTA6-Discord-Rich-Presence-Mod-<version>.zip.sha256
#   GTA6-Discord-Rich-Presence-Mod-<version>-ASI-and-INI-only.zip (just the two mod files)
#   GTA6-Discord-Rich-Presence-Mod-<version>-ASI-and-INI-only.zip.sha256

$ErrorActionPreference = "Stop"

$base  = "GTA6-Discord-Rich-Presence-Mod-$Version"
$full  = Join-Path $OutDir "$base.zip"
$min   = Join-Path $OutDir "$base-ASI-and-INI-only.zip"
$stage = Join-Path $OutDir "stage"

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null

Copy-Item "build/Release/GTA6DiscordRPC.asi" $stage
Copy-Item "GTA6DiscordRPC.ini" $stage
Copy-Item "docs/HOW-TO-INSTALL.txt" (Join-Path $stage "HOW-TO-INSTALL.txt")
Copy-Item "LICENSE" (Join-Path $stage "LICENSE.txt")
Copy-Item "THIRD_PARTY_NOTICES.md" $stage
Copy-Item "vendor/ViceHook/LICENSE" (Join-Path $stage "LICENSE-ViceHook.txt")

Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $full -Force
Compress-Archive -Path (Join-Path $stage "GTA6DiscordRPC.asi"), (Join-Path $stage "GTA6DiscordRPC.ini") -DestinationPath $min -Force

foreach ($zip in @($full, $min)) {
    $hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
    "$hash  $(Split-Path $zip -Leaf)" | Out-File -Encoding ascii "$zip.sha256"
}

Remove-Item -Recurse -Force $stage
Get-ChildItem $OutDir | Format-Table Name, Length -AutoSize
