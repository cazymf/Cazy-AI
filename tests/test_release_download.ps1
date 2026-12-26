# Exercise both download branches without network calls or real assets.
$ErrorActionPreference = 'Stop'
$WarningPreference = 'SilentlyContinue'
$stage = [System.IO.Directory]::CreateDirectory((Join-Path ([System.IO.Path]::GetTempPath()) ("cazy-stage-" + [guid]::NewGuid()))).FullName
$scriptFile = Join-Path $PSScriptRoot '../scripts/stage-ffmpeg.ps1'

function Invoke-WebRequest($Uri, $OutFile, [switch]$UseBasicParsing, $TimeoutSec) {
    $mockDownload.calls++
    if (!$UseBasicParsing -or $TimeoutSec -lt 1 -or !$Uri) { throw 'Missing download arguments.' }
    if ($mockDownload.calls -le $mockDownload.failed) {
        if (!$mockDownload.code) {
            throw [Net.WebException]::new('Mock timeout', [Net.WebExceptionStatus]::Timeout)
        }
        $errorResponse = [Exception]::new('Mock status')
        $errorResponse | Add-Member -NotePropertyName Response -NotePropertyValue ([pscustomobject]@{StatusCode=$mockDownload.code})
        throw $errorResponse
    }
    [IO.File]::WriteAllText($OutFile, 'corrupt for hash test')
}
function Start-Sleep($Seconds) {
    $mockDownload.waits += $Seconds
}
function Assert-Download([int]$Status, [int]$Failed, [bool]$SkipTools, [string]$Expected, [array]$Waits) {
    $mockDownload = @{ calls=0; code=$Status; failed=$Failed; waits=@() }
    $message = ''
    try {
        & $scriptFile -StagePath $stage -SkipExportTools:$SkipTools -QtRootPath ''
    } catch {
        $message = $_.Exception.Message
    }
    if ($message -notlike "*$Expected*" -or $mockDownload.calls -ne $Waits.Count + 1 -or
        ($mockDownload.waits -join ',') -ne ($Waits -join ',')) {
        throw "Status $Status failed after $($mockDownload.calls) attempts. $message"
    }
}

try {
    Assert-Download 503 2 $true 'license file does not match' @(2,4)
    Assert-Download 0 1 $false 'archive does not match' @(2)
    Assert-Download 429 4 $false 'Mock status' @(2,4,8)
    Assert-Download 403 1 $true 'Mock status' @()
    Assert-Download 404 1 $false 'Mock status' @()
    Assert-Download 200 0 $false 'archive does not match' @()
    # Only the licenses are local to the release checkout. The fetch and
    # integrity checks above also cover builds without that directory.
    $mockDownload = @{ calls=0; code=503; failed=4; waits=@() }
    $source = Join-Path $PSScriptRoot '../licenses'
    & $scriptFile -StagePath $stage -SkipExportTools -LicenseSourcePath $source -QtRootPath ''
    if ($mockDownload.calls -ne 0) { throw 'Release notices unexpectedly require a network connection.' }
    foreach ($name in @('Qt-LGPL-3.0.txt','GPL-3.0.txt','Qt-FFmpeg-LGPL-2.1.txt')) {
        if (!(Test-Path -LiteralPath (Join-Path $stage "licenses/$name") -PathType Leaf)) {
            throw "Missing release notice $name"
        }
    }
    'Offline notices, release fallback, denial, timeout and pinned digest checks passed.'
} finally {
    foreach ($name in @('Qt-LGPL-3.0.txt','GPL-3.0.txt','Qt-FFmpeg-LGPL-2.1.txt')) {
        $license = Join-Path $stage "licenses/$name"
        if (Test-Path -LiteralPath $license) { Remove-Item -LiteralPath $license }
    }
    $licenses = Join-Path $stage 'licenses'
    if (Test-Path -LiteralPath $licenses) { [System.IO.Directory]::Delete($licenses) }
    [System.IO.Directory]::Delete($stage)
}
