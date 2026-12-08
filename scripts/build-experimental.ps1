param(
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$QtRoot,
    [Parameter(Mandatory)][string]$FFmpegArchive,
    [Parameter(Mandatory)][string]$InnoCompiler,
    [string]$LicenseSource,
    [ValidateRange(1, 2147483647)][int]$Revision = 2
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$root = (New-Item -ItemType Directory -Path $OutputRoot -Force).FullName
$build = Join-Path $root 'build'
$stage = (New-Item -ItemType Directory -Path (Join-Path $root 'stage') -Force).FullName
$packaging = (New-Item -ItemType Directory -Path (Join-Path $root 'installer') -Force).FullName
$version = Select-String -LiteralPath (Join-Path $repo 'CMakeLists.txt') -Pattern '^project\(CazyAI VERSION (\d+\.\d+\.\d+)'
if (!$version) { throw 'Could not determine the Cazy AI base version.' }
$versionName = $version.Matches[0].Groups[1].Value + "-experimental.$Revision"

cmake -S $repo -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCAZY_EXPERIMENTAL=ON "-DCAZY_EXPERIMENTAL_REVISION=$Revision" "-DCMAKE_PREFIX_PATH=$QtRoot"
if ($LASTEXITCODE) { throw 'Experimental configuration failed.' }
cmake --build $build
if ($LASTEXITCODE) { throw 'Experimental compilation failed.' }

$binary = Join-Path $stage 'CazyAI.exe'
Copy-Item -LiteralPath (Join-Path $build 'CazyAI.exe') -Destination $binary -Force
& (Join-Path $QtRoot 'bin/windeployqt.exe') --release --no-translations --no-compiler-runtime $binary
if ($LASTEXITCODE) { throw 'Qt deployment failed.' }
$crt = Get-ChildItem -LiteralPath (Join-Path $env:VCToolsRedistDir 'x64') -Directory |
    Where-Object Name -Match '^Microsoft\.VC[0-9]+\.CRT$' | Select-Object -First 1
if (!$crt) { throw 'Visual Studio app-local runtime is unavailable.' }
Get-ChildItem -LiteralPath $crt.FullName -Filter '*.dll' -File | Copy-Item -Destination $stage
Copy-Item -LiteralPath (Join-Path $repo 'THIRD_PARTY.md') -Destination $stage
& (Join-Path $PSScriptRoot 'stage-ffmpeg.ps1') -StagePath $stage -ArchivePath $FFmpegArchive -QtRootPath $QtRoot -LicenseSourcePath $LicenseSource
$licenses = Join-Path $stage 'licenses'
Get-ChildItem -LiteralPath (Join-Path $build 'licenses') -Filter '*.txt' | Copy-Item -Destination $licenses
Copy-Item -LiteralPath (Join-Path $repo 'licenses/GL-Transitions.txt') -Destination $licenses
Copy-Item -LiteralPath (Join-Path $repo 'third_party/gl-transitions/LICENSE') -Destination (Join-Path $licenses 'GL-Transitions-Upstream.txt')

$oldPath = $env:PATH
try {
    $env:PATH = "$(Join-Path $stage 'tools/ffmpeg');$(Join-Path $QtRoot 'bin');$oldPath"
    ctest --test-dir $build --output-on-failure
    if ($LASTEXITCODE) { throw 'Experimental tests failed.' }

    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $process = Start-Process $binary -ArgumentList '--smoke-test' -WorkingDirectory $stage -WindowStyle Hidden -PassThru
    if (!$process.WaitForExit(15000) -or $process.ExitCode) { throw 'Packaged startup test failed.' }
} finally {
    $env:PATH = $oldPath
}

$definition = Join-Path $packaging 'CazyAI.Experimental.iss'
Copy-Item -LiteralPath (Join-Path $repo 'installer/CazyAI.Experimental.iss') -Destination $definition -Force
& $InnoCompiler "/DAppVersion=$versionName" /Qp $definition
if ($LASTEXITCODE) { throw 'The offline experimental installer could not be compiled.' }
$installer = Join-Path $root 'dist/CazyAI-Experimental-Setup.exe'
$checksum = (Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash.ToLowerInvariant()
"$checksum  CazyAI-Experimental-Setup.exe" | Set-Content -LiteralPath "$installer.sha256" -Encoding ascii
Write-Output $installer
