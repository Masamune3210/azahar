# Build script for Azahar
# Uses ninja + VS 2022 Build Tools + VS-bundled cmake
# .\build-azahar.ps1 [-Jobs <count>] builds and deploys the emulator.
# .\build-azahar.ps1 -Tests [-Jobs <count>] builds tests without deploying or running them.
# CMake's post-build discovery still launches the test executable to list its cases.
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateRange(1, [int]::MaxValue)]
    [int]$Jobs = [Environment]::ProcessorCount,

    [switch]$Tests
)

# Preserve the caller's environment across successful and failed builds.
$CallerEnvironment = [System.Environment]::GetEnvironmentVariables("Process")
try {
$SourceDir  = "$PSScriptRoot"
$BuildDir   = "$PSScriptRoot\build"
$VSPath     = "D:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
$MSVCToolsetVersion = "14.44.35207"
$MSVCToolsetPath = "$VSPath\VC\Tools\MSVC\$MSVCToolsetVersion"
$MSVCBin    = "$MSVCToolsetPath\bin\Hostx64\x64"
$NinjaPath  = "C:\Strawberry\c\bin\ninja.exe"
$CcachePath = "C:\Strawberry\c\bin\ccache.exe"
$CMakePath  = "$VSPath\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

foreach ($tool in @($NinjaPath, $CMakePath, "$MSVCBin\cl.exe", "$MSVCBin\link.exe", "$MSVCBin\lib.exe", "$MSVCBin\ml64.exe")) {
    if (-not (Test-Path $tool)) { Write-Error "Tool not found: $tool"; exit 1 }
}

# VsDevCmd expands PATH inside cmd.exe, whose batch parser rejects very long
# input lines. Initialize it with only core Windows paths, then merge the
# resulting Visual Studio paths back into the caller's original PATH.
$originalPath = [System.Environment]::GetEnvironmentVariable("Path", "Process")
$windowsRoot = [System.Environment]::GetEnvironmentVariable("SystemRoot", "Process")
if (-not $windowsRoot) { $windowsRoot = "C:\Windows" }
$vsBootstrapPath = @(
    "$windowsRoot\System32",
    $windowsRoot,
    "$windowsRoot\System32\Wbem",
    "$windowsRoot\System32\WindowsPowerShell\v1.0"
) -join ";"
[System.Environment]::SetEnvironmentVariable("Path", $vsBootstrapPath, "Process")

# Remove stale Visual Studio state inherited from the caller. The compiler and
# STL include/lib paths must come from the same MSVC toolset.
foreach ($name in @(
    "INCLUDE",
    "LIB",
    "LIBPATH",
    "VCINSTALLDIR",
    "VCToolsInstallDir",
    "VCToolsVersion",
    "VisualStudioVersion",
    "VSINSTALLDIR"
)) {
    [System.Environment]::SetEnvironmentVariable($name, $null, "Process")
}

# VsDevCmd also retains private initialization state across invocations.
foreach ($name in @([System.Environment]::GetEnvironmentVariables("Process").Keys)) {
    if ($name -match '^(VSCMD_|__VSCMD_|__VS|VCIDEInstallDir$|DevEnvDir$|WindowsSdk|WindowsSDK|UniversalCRTSdkDir$|UCRTVersion$|ExtensionSdkDir$|NETFXSDKDir$)') {
        [System.Environment]::SetEnvironmentVariable($name, $null, "Process")
    }
}

# Import MSVC environment via VsDevCmd
$VsDevCmd = "$VSPath\Common7\Tools\VsDevCmd.bat"
if (-not (Test-Path $VsDevCmd)) { Write-Error "VsDevCmd.bat not found at: $VsDevCmd"; exit 1 }
$envVars = & "C:\Windows\System32\cmd.exe" /c "`"$VsDevCmd`" -arch=x64 -vcvars_ver=$MSVCToolsetVersion -no_logo && set" 2>&1
$vsDevCmdExitCode = $LASTEXITCODE
foreach ($line in $envVars) {
    if ($line -match '^([^=]+)=(.*)$') {
        [System.Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
    }
}
$vsDevPath = [System.Environment]::GetEnvironmentVariable("Path", "Process")
$seenPathEntries =
    [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
$combinedPathEntries = foreach ($entry in (($vsDevPath + ";" + $originalPath) -split ";")) {
    $trimmedEntry = $entry.Trim()
    if ($trimmedEntry -and $seenPathEntries.Add($trimmedEntry)) {
        $trimmedEntry
    }
}
$combinedPath = $combinedPathEntries -join ";"
if ($combinedPath.Length -ge 32767) {
    Write-Error "Combined build PATH is too long for a Windows process environment."
    exit 1
}
[System.Environment]::SetEnvironmentVariable("Path", $combinedPath, "Process")

$resolvedToolsetPath = [System.Environment]::GetEnvironmentVariable("VCToolsInstallDir", "Process")
$toolsetEnvironmentValid =
    $resolvedToolsetPath -and
    [string]::Equals(
        $resolvedToolsetPath.TrimEnd("\"),
        $MSVCToolsetPath.TrimEnd("\"),
        [StringComparison]::OrdinalIgnoreCase
    )
if (-not $toolsetEnvironmentValid) {
    $vsDevCmdDiagnostics = @($envVars | Where-Object { $_ -notmatch '^[^=]+=.*$' }) -join [Environment]::NewLine
    Write-Error "VsDevCmd.bat did not initialize MSVC $MSVCToolsetVersion (exit code $vsDevCmdExitCode). $vsDevCmdDiagnostics"
    exit $(if ($vsDevCmdExitCode -ne 0) { $vsDevCmdExitCode } else { 1 })
}
if ($vsDevCmdExitCode -ne 0) {
    Write-Warning "VsDevCmd.bat returned exit code $vsDevCmdExitCode but initialized the requested MSVC environment; continuing after path validation."
}

$staleVsEntries = @("D:\Program Files\Microsoft Visual Studio\18\Community", "14.50.35717", "14.51.36231")
foreach ($name in @("Path", "INCLUDE", "LIB", "LIBPATH")) {
    $value = [System.Environment]::GetEnvironmentVariable($name, "Process")
    if ($value) {
        $filtered = foreach ($entry in ($value -split ";")) {
            if ([string]::IsNullOrWhiteSpace($entry)) {
                continue
            }

            $isStale = $false
            foreach ($staleEntry in $staleVsEntries) {
                if ($entry.IndexOf($staleEntry, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                    $isStale = $true
                    break
                }
            }

            if (-not $isStale) {
                $entry
            }
        }
        [System.Environment]::SetEnvironmentVariable($name, ($filtered -join ";"), "Process")
        $value = [System.Environment]::GetEnvironmentVariable($name, "Process")
    }

    foreach ($staleEntry in $staleVsEntries) {
        if ($value -and $value.IndexOf($staleEntry, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
            Write-Error "$name still contains stale Visual Studio entry: $staleEntry"
            exit 1
        }
    }
}

$CLPath = "$MSVCBin\cl.exe"
$LinkPath = "$MSVCBin\link.exe"
$LibPath = "$MSVCBin\lib.exe"
$ML64Path = "$MSVCBin\ml64.exe"
$WindowsSdkVersion = [System.Environment]::GetEnvironmentVariable("WindowsSDKLibVersion", "Process")
if (-not $WindowsSdkVersion) { $WindowsSdkVersion = "10.0.26100.0\" }
$WindowsSdkVersion = $WindowsSdkVersion.TrimEnd("\")
$WindowsSdkRoot = [System.Environment]::GetEnvironmentVariable("WindowsSdkDir", "Process")
if (-not $WindowsSdkRoot) { $WindowsSdkRoot = "C:\Program Files (x86)\Windows Kits\10\" }
$WindowsSdkIncludeRoot = Join-Path $WindowsSdkRoot "include\$WindowsSdkVersion"
$WindowsSdkLibRoot = Join-Path $WindowsSdkRoot "lib\$WindowsSdkVersion"
$NetFxSdkInclude = "C:\Program Files (x86)\Windows Kits\NETFXSDK\4.8\include\um"
$NetFxSdkLib = "C:\Program Files (x86)\Windows Kits\NETFXSDK\4.8\lib\um\x64"

$explicitIncludePaths = @(
    "$MSVCToolsetPath\include",
    "$MSVCToolsetPath\ATLMFC\include",
    "$VSPath\VC\Auxiliary\VS\include",
    "$WindowsSdkIncludeRoot\ucrt",
    "$WindowsSdkIncludeRoot\um",
    "$WindowsSdkIncludeRoot\shared",
    "$WindowsSdkIncludeRoot\winrt",
    "$WindowsSdkIncludeRoot\cppwinrt",
    $NetFxSdkInclude
) | Where-Object { Test-Path -LiteralPath $_ }

$requiredHeaders = @(
    "$MSVCToolsetPath\include\string",
    "$WindowsSdkIncludeRoot\ucrt\stdio.h",
    "$WindowsSdkIncludeRoot\um\Windows.h"
)
foreach ($header in $requiredHeaders) {
    if (-not (Test-Path -LiteralPath $header)) {
        Write-Error "Required MSVC/Windows SDK header not found: $header"
        exit 1
    }
}
[System.Environment]::SetEnvironmentVariable("INCLUDE", ($explicitIncludePaths -join ";"), "Process")

$explicitLibPaths = @(
    "$MSVCToolsetPath\lib\x64",
    "$MSVCToolsetPath\ATLMFC\lib\x64",
    "$WindowsSdkLibRoot\ucrt\x64",
    "$WindowsSdkLibRoot\um\x64",
    $NetFxSdkLib
) | Where-Object { Test-Path $_ }

if (-not ($explicitLibPaths | Where-Object { Test-Path (Join-Path $_ "kernel32.lib") })) {
    Write-Error "kernel32.lib was not found in the resolved Windows SDK library paths."
    exit 1
}

$LinkerFlags = ($explicitLibPaths | ForEach-Object { "/LIBPATH:`"$_`"" }) -join " "

# Use Visual Studio's read-only bundled vcpkg with a project-local manifest.
$VcpkgRoot = "D:\Program Files\Microsoft Visual Studio\18\Community\VC\vcpkg"
$VcpkgExe = Join-Path $VcpkgRoot "vcpkg.exe"
$VcpkgToolchain = Join-Path $VcpkgRoot "scripts\buildsystems\vcpkg.cmake"
foreach ($tool in @($VcpkgExe, $VcpkgToolchain)) {
    if (-not (Test-Path -LiteralPath $tool)) { Write-Error "vcpkg component not found: $tool"; exit 1 }
}
# Prefer native Windows CMake for vcpkg subprocesses as well.
$env:PATH = "$(Split-Path -Parent $CMakePath);$env:PATH"
$env:VCPKG_FORCE_SYSTEM_BINARIES = "1"
$env:VCPKG_ROOT = $VcpkgRoot
$env:VCPKG_VISUAL_STUDIO_PATH = $VSPath
$PhysicalDependencyRoot = Join-Path $SourceDir "build-dependencies"
New-Item -ItemType Directory -Force -Path $PhysicalDependencyRoot | Out-Null
$SubstExe = Join-Path $windowsRoot "System32\subst.exe"
$DependencyDrive = $null
foreach ($letter in @("A", "B")) {
    if (Get-PSDrive -Name $letter -ErrorAction SilentlyContinue) { continue }
    if ([System.IO.DriveInfo]::GetDrives().Name -contains ("{0}:\" -f $letter)) { continue }
    & $SubstExe ("{0}:" -f $letter) $PhysicalDependencyRoot
    if ($LASTEXITCODE -eq 0) {
        $DependencyDrive = "{0}:" -f $letter
        break
    }
}
if (-not $DependencyDrive) { throw "Neither A: nor B: is available for the dependency mapping." }
try {
$DependencyRoot = "$DependencyDrive\"
Write-Host "Dependency mapping: $DependencyDrive -> $PhysicalDependencyRoot"

$OverlayRoot = Join-Path $DependencyRoot "ports-5087d22-74f5ea4-x265fix"
$OverlayStamp = Join-Path $OverlayRoot ".ready"
if (-not (Test-Path -LiteralPath $OverlayStamp)) {
    # Fetch only the upstream port snapshots; do not modify or install another vcpkg.
    New-Item -ItemType Directory -Force -Path $OverlayRoot | Out-Null
    $PortRepo = Join-Path $OverlayRoot "source"
    if (-not (Test-Path (Join-Path $PortRepo ".git"))) {
        & git init $PortRepo
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    foreach ($port in @(@{ Name = "x264"; Ref = "5087d22fd76fe1844ca492866055dea3c34e7f52" }, @{ Name = "x265"; Ref = "5087d22fd76fe1844ca492866055dea3c34e7f52" }, @{ Name = "dav1d"; Ref = "74f5ea45ca78988784b810ad9bbb148ea7ff76d8" })) {
        & git -C $PortRepo fetch --depth 1 https://github.com/microsoft/vcpkg.git $port.Ref
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & git -C $PortRepo checkout FETCH_HEAD -- "ports/$($port.Name)"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    $X264Port = Join-Path $PortRepo "ports\x264\portfile.cmake"
    (Get-Content -LiteralPath $X264Port -Raw).Replace("GITLAB_URL https://code.videolan.org/", "GITLAB_URL https://code.videolan.org") | Set-Content -LiteralPath $X264Port -Encoding utf8
    $X265Port = Join-Path $PortRepo "ports\x265\portfile.cmake"
    $X265Fix = @'
vcpkg_replace_string(
    "${SOURCE_PATH}/source/cmake/CMakeASM_NASMInformation.cmake"
    [=[-I ${CMAKE_CURRENT_SOURCE_DIR}/../common/x86/]=]
    [=[-I "\"${CMAKE_CURRENT_SOURCE_DIR}/../common/x86/\""]=]
)

'@
    $X265Contents = Get-Content -LiteralPath $X265Port -Raw
    if (-not $X265Contents.Contains("vcpkg_check_features(")) { throw "Unexpected x265 port layout" }
    $X265Contents.Replace("vcpkg_check_features(", ($X265Fix + "vcpkg_check_features(")) | Set-Content -LiteralPath $X265Port -Encoding utf8

    New-Item -ItemType File -Force -Path $OverlayStamp | Out-Null
}
$OverlayPorts = Join-Path $OverlayRoot "source\ports"
$InstalledDir = Join-Path $DependencyRoot "installed"

$qtVersionMatches = @(Select-String -LiteralPath (Join-Path $SourceDir "CMakeLists.txt") -Pattern '^\s*download_qt\(([0-9]+\.[0-9]+\.[0-9]+)\)\s*$')
if ($qtVersionMatches.Count -ne 1) { throw "Could not determine the bundled Qt version from CMakeLists.txt." }
$QtVersion = $qtVersionMatches[0].Matches[0].Groups[1].Value
$QtRoot = Join-Path $BuildDir "externals\qt\$QtVersion\msvc2022_64"
$QtPackageDir = Join-Path $QtRoot "lib\cmake\Qt6"

function Test-QtCacheMatches([string]$CachePath, [string]$ExpectedRoot) {
    if (-not (Test-Path -LiteralPath $CachePath)) { return $false }
    $expectedRoot = $ExpectedRoot.Replace('\', '/').TrimEnd('/')
    $entries = @(Select-String -LiteralPath $CachePath -Pattern '^(Qt6[^:]*_DIR|QT_HOST_PATH|QT_TARGET_PATH):[^=]*=(.*)$')
    $found = @{}
    foreach ($entry in $entries) {
        $key = $entry.Matches[0].Groups[1].Value
        $path = $entry.Matches[0].Groups[2].Value.Replace('\', '/').TrimEnd('/')
        if ($path.EndsWith('-NOTFOUND', [StringComparison]::OrdinalIgnoreCase)) { continue }
        if ($key -eq 'QT_HOST_PATH' -or $key -eq 'QT_TARGET_PATH') {
            if (-not $path.Equals($expectedRoot, [StringComparison]::OrdinalIgnoreCase)) { return $false }
        } elseif (-not $path.StartsWith("$expectedRoot/", [StringComparison]::OrdinalIgnoreCase)) {
            return $false
        }
        $found[$key] = $true
    }
    return $found.ContainsKey('Qt6_DIR') -and $found.ContainsKey('Qt6Core_DIR') -and
           $found.ContainsKey('QT_HOST_PATH') -and $found.ContainsKey('QT_TARGET_PATH')
}

# Ninja owns normal CMake regeneration. Refresh the cache if its Qt packages or
# deployment tools don't all come from the bundled Qt installation.
$cmakeArgs = @(
    "-S", $SourceDir,
    "-B", $BuildDir,
    "-G", "Ninja",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_MAKE_PROGRAM=$NinjaPath",
    "-DCMAKE_C_COMPILER=$CLPath",
    "-DCMAKE_CXX_COMPILER=$CLPath",
    "-DCMAKE_ASM_COMPILER=$CLPath",
    "-DCMAKE_ASM_MASM_COMPILER=$ML64Path",
    "-DCMAKE_LINKER=$LinkPath",
    "-DCMAKE_AR=$LibPath",
    "-DCMAKE_EXE_LINKER_FLAGS=$LinkerFlags",
    "-DCMAKE_SHARED_LINKER_FLAGS=$LinkerFlags",
    "-DCMAKE_MODULE_LINKER_FLAGS=$LinkerFlags",
    "-DCMAKE_TOOLCHAIN_FILE=$VcpkgToolchain",
    "-DUSE_SYSTEM_QT=OFF",
    "-DQt6_DIR=$QtPackageDir",
    "-DQT_HOST_PATH=$QtRoot",
    "-DQT_TARGET_PATH=$QtRoot",
    "-DCMAKE_PREFIX_PATH=$QtRoot",
    "-DVCPKG_TARGET_TRIPLET=x64-windows-release",
    "-DVCPKG_OVERLAY_TRIPLETS=$SourceDir\vcpkg-triplets",
    "-DVCPKG_OVERLAY_PORTS=$OverlayPorts",
    "-DVCPKG_INSTALLED_DIR=$InstalledDir"
)
if ($Tests) {
    $cmakeArgs += "-DENABLE_TESTS=ON"
    # Catch2 discovery starts the executable before its post-build bundling step.
    $env:PATH = "$QtRoot\bin;$InstalledDir\x64-windows-release\bin;$env:PATH"
}
if (Test-Path -LiteralPath $CcachePath) {
    $cmakeArgs += "-DCMAKE_C_COMPILER_LAUNCHER=$CcachePath"
    $cmakeArgs += "-DCMAKE_CXX_COMPILER_LAUNCHER=$CcachePath"
} else {
    $cmakeArgs += "-DCMAKE_C_COMPILER_LAUNCHER="
    $cmakeArgs += "-DCMAKE_CXX_COMPILER_LAUNCHER="
}

$cmakeStateFiles = @(
    "$BuildDir\CMakeCache.txt",
    "$BuildDir\build.ninja",
    "$BuildDir\CMakeFiles\rules.ninja"
)
$missingCMakeState = @($cmakeStateFiles | Where-Object { -not (Test-Path -LiteralPath $_) })
$testsDisabled = $Tests -and -not (Select-String -Path "$BuildDir\CMakeCache.txt" -Pattern '^ENABLE_TESTS:BOOL=ON$' -Quiet -ErrorAction SilentlyContinue)
if ($missingCMakeState.Count -gt 0 -or -not (Select-String -Path "$BuildDir\CMakeCache.txt" -Pattern "^VCPKG_TARGET_TRIPLET:.*=x64-windows-release$" -Quiet) -or -not (Select-String -Path "$BuildDir\CMakeCache.txt" -Pattern ("^VCPKG_INSTALLED_DIR:.*=" + [regex]::Escape(($InstalledDir -replace "\\", "/")) + "$") -Quiet) -or -not (Test-QtCacheMatches "$BuildDir\CMakeCache.txt" $QtRoot)) {
    Write-Host "CMake build state is incomplete or uses a different Qt; refreshing it..." -ForegroundColor Cyan
    $bootstrapArgs = @("--fresh") + $cmakeArgs
    & $CMakePath @bootstrapArgs
    if ($LASTEXITCODE -ne 0) { Write-Error "CMake configure failed"; exit $LASTEXITCODE }
} elseif ($testsDisabled) {
    Write-Host "Enabling the test target in the existing CMake build..." -ForegroundColor Cyan
    & $CMakePath @cmakeArgs
    if ($LASTEXITCODE -ne 0) { Write-Error "CMake configure failed"; exit $LASTEXITCODE }
} else {
    Write-Host "Using the existing Ninja-managed CMake build graph." -ForegroundColor DarkGray
}
if (-not (Test-QtCacheMatches "$BuildDir\CMakeCache.txt" $QtRoot)) {
    throw "CMake resolved Qt packages or deployment tools outside $QtRoot. Refusing to build with mismatched Qt versions."
}

# Build
$target = if ($Tests) { "tests" } else { "citra_meta" }
Write-Host "Building $target with $Jobs parallel jobs..." -ForegroundColor Cyan
Push-Location $BuildDir
try {
    & $NinjaPath -j $Jobs $target
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Build FAILED (exit code $LASTEXITCODE)" -ForegroundColor Red
        exit $LASTEXITCODE
    }
    Write-Host "Build succeeded." -ForegroundColor Green
} finally {
    Pop-Location
}
if (-not (Test-QtCacheMatches "$BuildDir\CMakeCache.txt" $QtRoot)) {
    throw "CMake changed Qt packages or deployment tools during the build. Refusing to continue with mismatched Qt versions."
}
if ($Tests) {
    Write-Host "Test executable: $BuildDir\bin\Release\tests.exe" -ForegroundColor Cyan
    Write-Host "Run tests with: ctest --test-dir `"$BuildDir`" --output-on-failure" -ForegroundColor Cyan
    return
}

# Only reached if build succeeded (failures call exit above)
$ReleaseDir = "$BuildDir\bin\Release"
$DeployDir  = "F:\Emulation\Emulators\Azahar"
Write-Host "Deploying $ReleaseDir -> $DeployDir..." -ForegroundColor Cyan
$deployFailed = 0
foreach ($item in Get-ChildItem $ReleaseDir) {
    try {
        Copy-Item -LiteralPath $item.FullName -Destination $DeployDir -Recurse -Force -ErrorAction Stop
        Remove-Item $item.FullName -Recurse -Force -ErrorAction Stop
    } catch {
        Write-Warning "Failed to deploy $($item.Name): $_"
        $deployFailed++
    }
}
if ($deployFailed -gt 0) {
    Write-Host "Deploy finished with $deployFailed file(s) that could not be replaced (emulator still open?)." -ForegroundColor Yellow
    exit 1
}
Write-Host "Deploy complete." -ForegroundColor Green

} finally {
    & $SubstExe $DependencyDrive /D
    if ($LASTEXITCODE -ne 0) { Write-Warning "Could not release dependency mapping $DependencyDrive" }
}

} finally {
    foreach ($name in @([System.Environment]::GetEnvironmentVariables("Process").Keys)) {
        if (-not $CallerEnvironment.Contains($name)) {
            [System.Environment]::SetEnvironmentVariable($name, $null, "Process")
        }
    }
    foreach ($name in $CallerEnvironment.Keys) {
        [System.Environment]::SetEnvironmentVariable($name, $CallerEnvironment[$name], "Process")
    }
}
