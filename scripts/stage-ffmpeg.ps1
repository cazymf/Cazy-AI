param(
    [Parameter(Mandatory)]
    [string]$StagePath,
    [string]$ArchivePath,
    [string]$QtRootPath = $env:QT_ROOT_DIR,
    [switch]$SkipExportTools,
    [string]$LicenseSourcePath
)

$ErrorActionPreference = 'Stop'
function Save-ReleaseDependency([string]$Uri, [string]$Destination) {
    # GitHub can temporarily return 503 for a pinned archive or license.
    # Keep validation outside this loop. A bad hash or a denied request
    # is a build failure, never a reason to change sources.
    for ($attempt = 1; $attempt -le 4; $attempt++) {
        try {
            Invoke-WebRequest -Uri $Uri -OutFile $Destination -UseBasicParsing -TimeoutSec 240
            return
        } catch {
            $failure = $_.Exception
            $status = [int]$failure.Response.StatusCode
            $retry = $status -in @(408, 429, 500, 502, 503, 504)
            if (!$status) {
                $retry = $failure.Status -in @('ConnectFailure', 'ConnectionClosed', 'ReceiveFailure',
                    'SendFailure', 'Timeout', 'NameResolutionFailure') -or
                    $failure -is [System.Threading.Tasks.TaskCanceledException] -or
                    $failure.GetType().FullName -eq 'System.Net.Http.HttpRequestException'
            }
            if (!$retry -or $attempt -eq 4) { throw }
            $delay = 2 -shl ($attempt - 1)
            Write-Warning "Temporary download error ($status). Retrying in $delay seconds."
            Start-Sleep -Seconds $delay
        }
    }
}
$stage = (Resolve-Path -LiteralPath $StagePath).Path
if (!$SkipExportTools) {
    # Use the same pin as the published installer.
    $definition = Get-Content -LiteralPath (Join-Path $PSScriptRoot '../installer/CazyAI.iss') -Raw
    $pin = @{}
    foreach ($item in [regex]::Matches($definition, '(?m)^#define (FFmpegPackage|FFmpegTag|FFmpegSha256) "([^"\r\n]+)"')) {
        $pin[$item.Groups[1].Value] = $item.Groups[2].Value
    }
    if ($pin.Count -ne 3) { throw 'Could not read the installer FFmpeg pin.' }
    $package = $pin.FFmpegPackage
    $buildTag = $pin.FFmpegTag
    $archiveSha256 = $pin.FFmpegSha256
    $temporaryArchive = $null

    try {
        if (!$ArchivePath) {
            $temporaryArchive = [System.IO.Path]::GetTempFileName()
            $ArchivePath = $temporaryArchive
            $downloadUrl = "https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/$buildTag/$package.zip"
            Save-ReleaseDependency $downloadUrl $ArchivePath
        }
        if ((Get-FileHash -LiteralPath $ArchivePath -Algorithm SHA256).Hash -ne $archiveSha256) {
            throw 'The FFmpeg archive does not match the pinned SHA-256.'
        }

        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip = [System.IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $ArchivePath).Path)
        try {
            $files = @('ffmpeg.exe', 'ffprobe.exe', 'avcodec-62.dll', 'avdevice-62.dll',
                'avfilter-11.dll', 'avformat-62.dll', 'avutil-60.dll', 'swresample-6.dll', 'swscale-9.dll')
            $toolDir = (New-Item -Path (Join-Path $stage 'tools/ffmpeg') -ItemType Directory -Force).FullName
            foreach ($name in $files + 'LICENSE.txt') {
                $entryPath = if ($name -eq 'LICENSE.txt') { "$package/$name" } else { "$package/bin/$name" }
                $entry = $zip.GetEntry($entryPath)
                if (!$entry) { throw "Missing file in FFmpeg archive: $entryPath" }
                [System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $toolDir $name), $true)
            }
        } finally {
            $zip.Dispose()
        }
    } finally {
        if ($temporaryArchive) { Remove-Item -LiteralPath $temporaryArchive }
    }

    $oldPath = $env:PATH
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    try {
        $configuration = & (Join-Path $toolDir 'ffmpeg.exe') -version
        if ($LASTEXITCODE -ne 0) { throw "FFmpeg startup failed with exit code $LASTEXITCODE." }
        $configuration | Set-Content -LiteralPath (Join-Path $toolDir 'BUILD-CONFIGURATION.txt') -Encoding utf8
        & (Join-Path $toolDir 'ffprobe.exe') -version | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "FFprobe startup failed with exit code $LASTEXITCODE." }
    } finally {
        $env:PATH = $oldPath
    }
}

$licenseDir = (New-Item -Path (Join-Path $stage 'licenses') -ItemType Directory -Force).FullName
$licenseFiles = @(
    @{
        Name = 'Qt-LGPL-3.0.txt'
        Url = 'https://raw.githubusercontent.com/qt/qtbase/c07c2d5a527a644d36e7853d55132ae38921682f/LICENSES/LGPL-3.0-only.txt'
        Hash = 'da7eabb7bafdf7d3ae5e9f223aa5bdc1eece45ac569dc21b3b037520b4464768'
    },
    @{
        Name = 'GPL-3.0.txt'
        Url = 'https://raw.githubusercontent.com/qt/qtbase/c07c2d5a527a644d36e7853d55132ae38921682f/LICENSES/GPL-3.0-only.txt'
        Hash = '8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903'
    },
    @{
        Name = 'Qt-FFmpeg-LGPL-2.1.txt'
        Url = 'https://raw.githubusercontent.com/FFmpeg/FFmpeg/b08d7969c550a804a59511c7b83f2dd8cc0499b8/COPYING.LGPLv2.1'
        Hash = 'b634ab5640e258563c536e658cad87080553df6f34f62269a21d554844e58bfe'
    }
)
foreach ($license in $licenseFiles) {
    $destination = Join-Path $licenseDir $license.Name
    $existing = if ($LicenseSourcePath) { Join-Path $LicenseSourcePath $license.Name }
    if ($existing -and (Test-Path -LiteralPath $existing -PathType Leaf)) {
        Copy-Item -LiteralPath $existing -Destination $destination
    } else {
        Save-ReleaseDependency $license.Url $destination
    }
    if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $license.Hash) {
        throw "The license file does not match its pinned SHA-256: $($license.Name)"
    }
}

if ($QtRootPath) {
    $sbom = Join-Path $QtRootPath 'sbom'
    Get-ChildItem -LiteralPath $sbom -Filter '*.spdx*' -File | Copy-Item -Destination $licenseDir
}
