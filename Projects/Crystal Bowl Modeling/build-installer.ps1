# SPDX-License-Identifier: AGPL-3.0-only
param(
    [string]$BuildDirectory = "$PSScriptRoot/build",
    [string]$SourceDirectory = "$PSScriptRoot/build-release/resona-repo",
    [string]$OutputDirectory = "$PSScriptRoot/build-release/dist",
    [string]$InnoCompiler
)

$ErrorActionPreference = 'Stop'
if (!$InnoCompiler) {
    $InnoCompiler = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
    if (!$InnoCompiler) {
        $roots = @([Environment]::GetEnvironmentVariable('ProgramFiles(x86)'), $env:ProgramFiles, "$env:LOCALAPPDATA/Programs")
        foreach ($root in $roots) {
            if (!$root) { continue }
            $candidate = Join-Path $root 'Inno Setup 6/ISCC.exe'
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                $InnoCompiler = $candidate
                break
            }
        }
    }
}
if (!$InnoCompiler -or !(Test-Path -LiteralPath $InnoCompiler -PathType Leaf)) {
    throw 'Inno Setup 6.4+ compiler not found. Install Inno Setup or specify -InnoCompiler.'
}

$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$source = (Resolve-Path -LiteralPath $SourceDirectory).Path
$artifacts = Join-Path $build 'CrystalBowl_artefacts/Release'
$bundle = 'SONFORM Resona.vst3'
$manifestFile = Join-Path $artifacts "VST3/$bundle/Contents/Resources/moduleinfo.json"
$standaloneFile = Join-Path $artifacts 'Standalone/SONFORM Resona.exe'
$manifest = Get-Content -LiteralPath $manifestFile -Raw | ConvertFrom-Json
$version = $manifest.Version
if ($version -notmatch '^\d+\.\d+\.\d+$' -or
    (Get-Item -LiteralPath $standaloneFile).VersionInfo.ProductVersion -notin @($version, "$version.0")) {
    throw 'The VST3 and standalone must have the same three-part release version.'
}

$sourceTag = "v$version"
$sourceTree = & git -C $source rev-parse --verify "refs/tags/$sourceTag^{tree}"
if ($LASTEXITCODE) { throw "Corresponding source tag $sourceTag is missing." }
$headTree = & git -C $source rev-parse --verify 'HEAD^{tree}'
if ($LASTEXITCODE -or $headTree -ne $sourceTree) {
    throw "Source checkout does not match $sourceTag."
}
$sourceChanges = @(& git -C $source status --porcelain --untracked-files=no)
if ($LASTEXITCODE -or $sourceChanges.Count) {
    throw 'Commit source changes before building the installer.'
}

$null = New-Item -ItemType Directory -Path $OutputDirectory -Force
$output = (Resolve-Path -LiteralPath $OutputDirectory).Path
$recipe = Join-Path $PSScriptRoot 'installer/SONFORM-Resona.iss'
$stage = Join-Path $build ('installer-stage-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $stage

try {
    $payloadBundle = Join-Path $stage "$bundle/Contents"
    $null = New-Item -ItemType Directory -Path "$payloadBundle/x86_64-win", "$payloadBundle/Resources"
    Copy-Item -LiteralPath (Join-Path $artifacts "VST3/$bundle/Contents/x86_64-win/$bundle") -Destination "$payloadBundle/x86_64-win"
    Copy-Item -LiteralPath $manifestFile -Destination "$payloadBundle/Resources"
    Copy-Item -LiteralPath $standaloneFile, (Join-Path $source 'LICENSE.md') -Destination $stage

    $archive = Join-Path $stage 'Source.zip'
    & git -C $source archive --format=zip "--output=$archive" "refs/tags/$sourceTag"
    if ($LASTEXITCODE) { throw 'Could not archive the corresponding source.' }

    & $InnoCompiler "/DReleaseVersion=$version" "/DPayload=$stage" "/DSetupOutput=$stage" $recipe | Out-Host
    if ($LASTEXITCODE) { throw 'Inno Setup compilation failed.' }

    $name = "SONFORM-Resona-$version-Windows-x64-Setup.exe"
    $destination = Join-Path $output $name
    Move-Item -LiteralPath (Join-Path $stage $name) -Destination $destination -Force
    $digest = (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant()
    "$digest  $name" | Set-Content -LiteralPath "$destination.sha256" -Encoding ascii
    Write-Output $destination
} finally {
    $resolvedStage = (Resolve-Path -LiteralPath $stage).Path
    if ((Split-Path -Parent $resolvedStage) -eq $build -and
        (Split-Path -Leaf $resolvedStage) -match '^installer-stage-[0-9a-f]{32}$') {
        Remove-Item -LiteralPath $resolvedStage -Force -Recurse
    }
}
