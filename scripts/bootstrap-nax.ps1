<#
.SYNOPSIS
    Build the pinned Nax compiler and Windows runtime from source.

.DESCRIPTION
    Reproduces the Windows half of the Nax toolchain:

      1. reuse a checkout at the pinned commit, a checksum-verified tarball,
         or a shallow clone of the weekly tag;
      2. build lib/windows_amd64/libruntime.a with Zig's clang driver;
      3. build build-release/nax.exe with the MSYS2 UCRT64 GCC toolchain.

    The compiler is a native Windows PE binary; MSYS2 is only the build shell
    and the providers of the runtime DLLs nax.exe itself links against. No
    WSL, Linux runner, or Linux cross-compiled artifact is used.
#>
param(
    [string]$NaxSrc,
    [string]$ToolchainDir,
    [switch]$InstallZig,
    [switch]$Force
)

$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $Root

$NaxTag = 'weekly.2026.50'
$NaxCommit = 'f19737caacc3a7aa270a74ae79ff0cd67fe79bce'
$NaxTarballSha256 = 'ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568'
$NaxTarballUrl = "https://codeload.github.com/naxlang/nax/tar.gz/refs/tags/$NaxTag"
$NaxGitUrl = 'https://github.com/naxlang/nax.git'
$CompilerLivenessPatch = Join-Path $Root 'scripts\patches\nax-compiler-liveness.patch'
$ZigVersion = '0.14.1'
$ZigWindowsSha256 = '554f5378228923ffd558eac35e21af020c73789d87afeabf4bfd16f2e6feed2c'
$ZigWindowsUrl = "https://ziglang.org/download/$ZigVersion/zig-x86_64-windows-$ZigVersion.zip"

if (-not $ToolchainDir) {
    $ToolchainDir = if ($env:NAX_TOOLCHAIN_DIR) { $env:NAX_TOOLCHAIN_DIR } else { Join-Path $Root '.toolchain' }
}
New-Item -ItemType Directory -Force -Path $ToolchainDir | Out-Null
if (-not $NaxSrc) { $NaxSrc = Join-Path $ToolchainDir 'nax-src' }
$NaxSrc = [System.IO.Path]::GetFullPath($NaxSrc)
$ToolchainDir = [System.IO.Path]::GetFullPath($ToolchainDir)

function Download([string]$Url, [string]$Out) {
    Write-Host "downloading $Url"
    $curl = Get-Command curl.exe -ErrorAction SilentlyContinue
    if ($curl) {
        & $curl.Source -fL --ssl-no-revoke --retry 5 --retry-delay 3 --connect-timeout 25 -o $Out $Url
        if ($LASTEXITCODE -ne 0) { throw "curl failed for $Url" }
    } else {
        Invoke-WebRequest -Uri $Url -OutFile $Out -UseBasicParsing
    }
}

function Assert-Sha256([string]$Path, [string]$Expected) {
    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $Expected.ToLowerInvariant()) {
        throw "SHA-256 mismatch for $Path`: expected $Expected, got $actual"
    }
    Write-Host "verified SHA-256 $actual"
}

function Get-NaxSource {
    if (-not $Force -and (Test-Path (Join-Path $NaxSrc '.git'))) {
        $head = (& git -C $NaxSrc rev-parse HEAD 2>$null)
        if ($LASTEXITCODE -eq 0 -and $head.Trim() -eq $NaxCommit) {
            Write-Host "reusing Nax source at $NaxSrc ($NaxCommit)"
            return $NaxSrc
        }
    }

    $tarball = Join-Path $ToolchainDir "nax-$NaxTag.tar.gz"
    if (-not $Force -and (Test-Path $tarball)) {
        $actual = (Get-FileHash -LiteralPath $tarball -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($actual -eq $NaxTarballSha256) {
            Write-Host "reusing checksum-verified tarball $tarball"
            return (Reset-ExtractedSource $tarball)
        }
        Write-Host "ignoring tarball with unexpected SHA-256 $actual"
    }

    if ($Force -and (Test-Path $NaxSrc)) {
        Remove-Item -LiteralPath $NaxSrc -Recurse -Force
    }
    if (-not (Test-Path $NaxSrc)) {
        Write-Host "cloning Nax $NaxTag ($NaxCommit) into $NaxSrc"
        & git clone --depth 1 --branch $NaxTag $NaxGitUrl $NaxSrc
        if ($LASTEXITCODE -ne 0) { throw "git clone failed for $NaxGitUrl" }
    }
    $head = (& git -C $NaxSrc rev-parse HEAD).Trim()
    if ($head -ne $NaxCommit) {
        throw "Nax checkout is $head but the pin is $NaxCommit"
    }
    Write-Host "Nax source pinned at $head"
    return $NaxSrc
}

function Reset-ExtractedSource([string]$Tarball) {
    $staging = Join-Path $ToolchainDir 'nax-extract'
    if (Test-Path $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $staging | Out-Null
    & tar.exe -xzf $Tarball -C $staging
    if ($LASTEXITCODE -ne 0) { throw "tar failed for $Tarball" }
    $inner = Get-ChildItem -Path $staging -Directory | Select-Object -First 1
    if (-not $inner) { throw "tarball did not contain a source directory" }
    if (Test-Path $NaxSrc) { Remove-Item -LiteralPath $NaxSrc -Recurse -Force }
    Move-Item -LiteralPath $inner.FullName -Destination $NaxSrc
    Write-Host "extracted $Tarball to $NaxSrc"
    return $NaxSrc
}

function Repair-NaxFloatConstantKey {
    # Mirrors scripts/patches/nax-float-constant-key.patch. Windows-hosted
    # compilers have a 32-bit long, so the old "%ld" key truncated the 64-bit
    # float bit pattern and collapsed distinct constants such as 1.0 and 1000.0.
    $lowerH = Join-Path $NaxSrc 'src\lower\lower.h'
    $source = [System.IO.File]::ReadAllText($lowerH, [System.Text.Encoding]::UTF8)
    $fixed = 'key = dsprintf("f%d:%016llx", imm->kind, (unsigned long long) imm->uint_value);'
    if ($source.Contains($fixed)) {
        Write-Host 'Nax float constant dedup fix already applied'
        return
    }

    $broken = 'key = dsprintf("f%d:%ld", imm->kind, imm->int_value);'
    if (([regex]::Matches($source, [regex]::Escape($broken))).Count -ne 1) {
        throw "could not apply the Nax float constant dedup fix to $lowerH"
    }

    $source = $source.Replace($broken, $fixed)
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($lowerH, $source, $utf8)
    Write-Host 'patched Nax float constant dedup key'
}

function Repair-NaxInt64ConstantFold {
    # Mirrors scripts/patches/nax-windows-int64-fold.patch. Windows has a
    # 32-bit long, so "%ld" truncates folded int64 constants. INT64_MIN and
    # INT64_MAX literal expressions otherwise collapse to zero on Windows.
    $analyzerC = Join-Path $NaxSrc 'src\semantic\analyzer.c'
    $source = [System.IO.File]::ReadAllText($analyzerC, [System.Text.Encoding]::UTF8)
    $fixed = 'snprintf(result_literal->value, 32, "%lld", (long long) result);'
    $broken = 'snprintf(result_literal->value, 32, "%ld", result);'
    $brokenCount = ([regex]::Matches($source, [regex]::Escape($broken))).Count
    if ($brokenCount -eq 0 -and $source.Contains($fixed)) {
        Write-Host 'Nax int64 constant fold fix already applied'
        return
    }
    if ($brokenCount -ne 2) {
        throw "could not apply the Nax int64 constant fold fix to $analyzerC"
    }

    $source = $source.Replace($broken, $fixed)
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($analyzerC, $source, $utf8)
    Write-Host 'patched Nax int64 constant folding'
}

function Repair-NaxWindowsRenameReplace {
    # Mirrors scripts/patches/nax-windows-rename-replace.patch. The UCRT
    # _wrename used by the pinned runtime fails when the destination exists,
    # so atomic document saves cannot replace an existing file on Windows.
    $windowsUtf8C = Join-Path $NaxSrc 'runtime\nutils\windows_utf8.c'
    $source = [System.IO.File]::ReadAllText($windowsUtf8C, [System.Text.Encoding]::UTF8)
    if ($source.Contains('MOVEFILE_REPLACE_EXISTING')) {
        Write-Host 'Nax Windows rename replace fix already applied'
        return
    }

    $broken = '    int status = _wrename(wide_old, wide_new);'
    if (([regex]::Matches($source, [regex]::Escape($broken))).Count -ne 1) {
        throw "could not apply the Nax Windows rename replace fix to $windowsUtf8C"
    }

    $fixed = @'
    int status = 0;
    SetLastError(ERROR_SUCCESS);
    if (MoveFileExW(wide_old, wide_new,
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        DWORD error = GetLastError();
        switch (error) {
            case ERROR_FILE_NOT_FOUND:
            case ERROR_PATH_NOT_FOUND:
                errno = ENOENT;
                break;
            case ERROR_ACCESS_DENIED:
            case ERROR_SHARING_VIOLATION:
            case ERROR_LOCK_VIOLATION:
                errno = EACCES;
                break;
            case ERROR_ALREADY_EXISTS:
            case ERROR_FILE_EXISTS:
                errno = EEXIST;
                break;
            case ERROR_NOT_SAME_DEVICE:
                errno = EXDEV;
                break;
            case ERROR_DISK_FULL:
            case ERROR_HANDLE_DISK_FULL:
                errno = ENOSPC;
                break;
            case ERROR_NOT_ENOUGH_MEMORY:
            case ERROR_OUTOFMEMORY:
                errno = ENOMEM;
                break;
            default:
                errno = EIO;
                break;
        }
        status = -1;
    }
'@
    $source = $source.Replace($broken, $fixed)
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($windowsUtf8C, $source, $utf8)
    Write-Host 'patched Nax Windows rename to replace existing files'
}

function Repair-NaxWindowsArenaCrossRegion {
    # Mirrors scripts/patches/nax-windows-arena-cross-region.patch. A large
    # span can cross adjacent 64 MB arena reservations; Windows rejects one
    # VirtualAlloc/VirtualFree call across that boundary.
    $helperH = Join-Path $NaxSrc 'utils\helper.h'
    $source = [System.IO.File]::ReadAllText($helperH, [System.Text.Encoding]::UTF8)
    if ($source.Contains('win_commit_range')) {
        Write-Host 'Nax Windows arena cross-region fix already applied'
        return
    }
    $newline = if ($source.Contains("`r`n")) { "`r`n" } else { "`n" }
    $source = $source.Replace("`r`n", "`n")

    $anchor = 'static inline void *sys_memory_reserve(void *hint, uint64_t size) {'
    $helpers = @'
#ifdef __WINDOWS
// A span can cross adjacent arena reservations. VirtualAlloc/VirtualFree
// cannot operate on a range that crosses an allocation boundary, so walk the
// range in VirtualQuery regions and apply the operation to each region.
static inline bool win_commit_range(void *addr, uint64_t size) {
    uint8_t *cursor = (uint8_t *) addr;
    uint8_t *end = cursor + size;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info;
        if (VirtualQuery(cursor, &info, sizeof(info)) == 0) {
            return false;
        }
        uint64_t chunk = (uint64_t) (end - cursor);
        if (chunk > info.RegionSize) {
            chunk = info.RegionSize;
        }
        if (chunk == 0) {
            return false;
        }

        if (info.State == MEM_RESERVE) {
            if (VirtualAlloc(cursor, (SIZE_T) chunk, MEM_COMMIT, PAGE_READWRITE) != cursor) {
                return false;
            }
        } else if (info.State != MEM_COMMIT) {
            return false;
        }
        cursor += chunk;
    }
    return true;
}

static inline bool win_discard_range(void *addr, uint64_t size) {
    uint8_t *cursor = (uint8_t *) addr;
    uint8_t *end = cursor + size;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info;
        if (VirtualQuery(cursor, &info, sizeof(info)) == 0) {
            return false;
        }
        uint64_t chunk = (uint64_t) (end - cursor);
        if (chunk > info.RegionSize) {
            chunk = info.RegionSize;
        }
        if (chunk == 0) {
            return false;
        }

        if (info.State == MEM_COMMIT) {
            if (VirtualFree(cursor, (SIZE_T) chunk, MEM_DECOMMIT) == 0) {
                return false;
            }
        } else if (info.State != MEM_RESERVE) {
            return false;
        }
        cursor += chunk;
    }
    return true;
}
#endif

'@
    $helpers = $helpers.Replace("`r`n", "`n")
    if (([regex]::Matches($source, [regex]::Escape($anchor))).Count -ne 1) {
        throw "could not apply the Nax Windows arena cross-region fix to $helperH"
    }
    $source = $source.Replace($anchor, $helpers + $anchor)

    $oldMap = @'
    void *ptr = VirtualAlloc(hint, (SIZE_T) size, MEM_COMMIT, PAGE_READWRITE);
    assertf(ptr == hint, "runtime VirtualAlloc commit failed: %lu", (unsigned long) GetLastError());
    return ptr;
'@
    $newMap = @'
    if (!win_commit_range(hint, size)) {
        fprintf(stderr, "runtime VirtualAlloc commit failed: %lu\n", (unsigned long) GetLastError());
        abort();
    }
    return hint;
'@
    $oldMap = $oldMap.Replace("`r`n", "`n")
    $newMap = $newMap.Replace("`r`n", "`n")
    if (([regex]::Matches($source, [regex]::Escape($oldMap))).Count -ne 1) {
        throw "could not find the Nax sys_memory_map Windows block in $helperH"
    }
    $source = $source.Replace($oldMap, $newMap)

    $oldUnused = @'
    bool decommitted = VirtualFree(addr, (SIZE_T) size, MEM_DECOMMIT) != 0;
    assertf(decommitted, "runtime VirtualFree decommit failed: %lu", (unsigned long) GetLastError());
'@
    $newUnused = @'
    if (!win_discard_range(addr, size)) {
        fprintf(stderr, "runtime VirtualFree decommit failed: %lu\n", (unsigned long) GetLastError());
        abort();
    }
'@
    $oldUnused = $oldUnused.Replace("`r`n", "`n")
    $newUnused = $newUnused.Replace("`r`n", "`n")
    if (([regex]::Matches($source, [regex]::Escape($oldUnused))).Count -ne 1) {
        throw "could not find the Nax sys_memory_unused Windows block in $helperH"
    }
    $source = $source.Replace($oldUnused, $newUnused)

    $oldUsed = @'
    void *ptr = VirtualAlloc(addr, (SIZE_T) size, MEM_COMMIT, PAGE_READWRITE);
    assertf(ptr == addr, "runtime VirtualAlloc recommit failed: %lu", (unsigned long) GetLastError());
'@
    $newUsed = @'
    if (!win_commit_range(addr, size)) {
        fprintf(stderr, "runtime VirtualAlloc recommit failed: %lu\n", (unsigned long) GetLastError());
        abort();
    }
'@
    $oldUsed = $oldUsed.Replace("`r`n", "`n")
    $newUsed = $newUsed.Replace("`r`n", "`n")
    if (([regex]::Matches($source, [regex]::Escape($oldUsed))).Count -ne 1) {
        throw "could not find the Nax sys_memory_used Windows block in $helperH"
    }
    $source = $source.Replace($oldUsed, $newUsed)

    $source = $source.Replace("`n", $newline)
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($helperH, $source, $utf8)
    Write-Host 'patched Nax Windows arena commit/decommit across reservations'
}

function Repair-NaxCompilerLiveness {
    # Mirrors scripts/patches/nax-compiler-liveness.patch: string-table dedup,
    # per-closure/per-global ELF sections, fndef/rtype/global liveness, and the
    # optional code-size peephole. Applying the whole patch with git keeps the
    # Windows source identical to the Unix bootstrap; `patch` is not shipped
    # with Git for Windows.
    if (-not (Test-Path -LiteralPath $CompilerLivenessPatch)) {
        throw "missing Nax compiler patch: $CompilerLivenessPatch"
    }
    $customLinksH = Join-Path $NaxSrc 'utils\custom_links.h'
    $source = [System.IO.File]::ReadAllText($customLinksH, [System.Text.Encoding]::UTF8)
    if ($source.Contains('NAX_FNDEF_LIVENESS')) {
        Write-Host 'Nax compiler liveness patch already applied'
        return
    }
    $git = Get-Command git -ErrorAction SilentlyContinue
    if (-not $git) {
        throw 'git is required to apply scripts/patches/nax-compiler-liveness.patch on Windows.'
    }
    # A Git checkout on Windows may materialize both the patch and the Nax
    # sources with CRLF. Normalize the patch and every target file to LF so
    # git applies the same bytes as on Linux/macOS; a genuine mismatch still
    # fails the --check below.
    $targets = @(
        'src\binary\arch\amd64.h',
        'src\binary\linker.h',
        'src\build\build.c',
        'src\lir.c',
        'src\lir.h',
        'src\native\amd64.c',
        'src\symbol\symbol.h',
        'src\types.h',
        'utils\custom_links.c',
        'utils\custom_links.h'
    )
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    foreach ($relative in $targets) {
        $target = Join-Path $NaxSrc $relative
        if (-not (Test-Path -LiteralPath $target)) {
            throw "missing Nax source for compiler liveness patch: $target"
        }
        $text = [System.IO.File]::ReadAllText($target, [System.Text.Encoding]::UTF8)
        $normalized = $text.Replace("`r`n", "`n").Replace("`r", "`n")
        if ($normalized -ne $text) {
            [System.IO.File]::WriteAllText($target, $normalized, $utf8)
        }
    }
    $patchText = [System.IO.File]::ReadAllText($CompilerLivenessPatch, [System.Text.Encoding]::UTF8)
    $lfPatch = [System.IO.Path]::Combine([System.IO.Path]::GetTempPath(),
        "nax-compiler-liveness.$PID.lf.patch")
    [System.IO.File]::WriteAllText($lfPatch, $patchText.Replace("`r`n", "`n").Replace("`r", "`n"), $utf8)
    try {
        & $git.Source -C $NaxSrc apply --check -p1 $lfPatch
        if ($LASTEXITCODE -ne 0) {
            throw "nax-compiler-liveness.patch does not apply cleanly to $NaxSrc"
        }
        & $git.Source -C $NaxSrc apply -p1 $lfPatch
        if ($LASTEXITCODE -ne 0) {
            throw "failed to apply nax-compiler-liveness.patch to $NaxSrc"
        }
    } finally {
        if (Test-Path -LiteralPath $lfPatch) {
            Remove-Item -LiteralPath $lfPatch -Force
        }
    }
    Write-Host 'patched Nax compiler liveness, sections, and metadata dedup'
}

function Resolve-Zig {
    $candidates = @($env:ZIG, (Join-Path $ToolchainDir 'zigwheel\ziglang\zig.exe'), (Join-Path $ToolchainDir 'zig\zig.exe'))
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) { return (Resolve-Path $candidate).Path }
    }
    $command = Get-Command zig -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    if (-not $InstallZig) {
        throw 'Zig 0.14.1 was not found. Re-run with -InstallZig or install it separately.'
    }
    $zip = Join-Path $ToolchainDir "zig-$ZigVersion-windows.zip"
    if (-not (Test-Path $zip)) { Download $ZigWindowsUrl $zip }
    Assert-Sha256 $zip $ZigWindowsSha256
    $dest = Join-Path $ToolchainDir 'zig'
    if (Test-Path $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Expand-Archive -LiteralPath $zip -DestinationPath $dest -Force
    $inner = Get-ChildItem -Path $dest -Directory | Select-Object -First 1
    if (-not $inner) { throw 'Zig archive did not contain a directory' }
    $found = Get-ChildItem -Path $inner.FullName -Recurse -Filter zig.exe | Select-Object -First 1
    if (-not $found) { throw 'zig.exe was not found in the archive' }
    return $found.FullName
}

$NaxSrc = Get-NaxSource
Repair-NaxFloatConstantKey
Repair-NaxInt64ConstantFold
Repair-NaxWindowsRenameReplace
Repair-NaxWindowsArenaCrossRegion
Repair-NaxCompilerLiveness

$zig = Resolve-Zig
$gcc = Get-Command gcc -ErrorAction SilentlyContinue
$msys = if ($gcc) { Split-Path $gcc.Source } elseif (Test-Path 'C:\msys64\ucrt64\bin') { 'C:\msys64\ucrt64\bin' } else { $null }
if (-not $msys) {
    throw 'MSYS2 UCRT64 was not found at C:\msys64\ucrt64\bin. Install it with: winget install MSYS2.MSYS2'
}
$env:PATH = "$(Split-Path $zig);$msys;$env:PATH"
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $ToolchainDir 'zig-cache-global'
$env:ZIG_LOCAL_CACHE_DIR = Join-Path $ToolchainDir 'zig-cache-local'
$env:NAX_ROOT = $NaxSrc

Write-Host "== toolchain =="
& $zig version
& gcc --version | Select-Object -First 1
& cmake --version | Select-Object -First 1
& ninja --version

$toolchainFile = Join-Path $NaxSrc 'cmake\windows-amd64-toolchain.cmake'
if (-not (Test-Path $toolchainFile)) { throw "missing $toolchainFile" }

# GitHub Actions restores .toolchain from a previous runner.  CMake stores the
# absolute path of the Zig executable in CMakeCache.txt, and setup-zig uses a
# different temporary directory on every run, so a cached build directory makes
# CMake reject the now-missing compiler path.  Build products are intentionally
# not part of the reusable toolchain state.
foreach ($buildDir in @(
    (Join-Path $NaxSrc 'build-runtime'),
    (Join-Path $NaxSrc 'build-release')
)) {
    if (Test-Path -LiteralPath $buildDir) {
        Remove-Item -LiteralPath $buildDir -Recurse -Force
    }
}

Push-Location $NaxSrc
try {
    Write-Host '== configure runtime =='
    & cmake -S runtime -B build-runtime -G Ninja `
        -DCMAKE_BUILD_TYPE=Release `
        -DCMAKE_TOOLCHAIN_FILE="$($toolchainFile -replace '\\', '/')" `
        -DCMAKE_SYSTEM_PROCESSOR=amd64
    if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed for the runtime' }

    Write-Host '== build runtime =='
    & cmake --build build-runtime --target runtime --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'runtime build failed' }
    $runtime = Join-Path $NaxSrc 'lib\windows_amd64\libruntime.a'
    if (-not (Test-Path $runtime)) { throw "runtime artifact missing: $runtime" }

    Write-Host '== configure compiler =='
    & cmake -S . -B build-release -G Ninja `
        -DCMAKE_BUILD_TYPE=Release `
        -DCMAKE_SYSTEM_PROCESSOR=amd64 `
        -DBUILD_TESTING=OFF `
        -DNAX_BUILD_NLS=OFF `
        -DNAX_BUILD_NPKG=OFF
    if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed for the compiler' }

    Write-Host '== build compiler =='
    & cmake --build build-release --target nax --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'compiler build failed' }
} finally {
    Pop-Location
}

$nax = Join-Path $NaxSrc 'build-release\nax.exe'
if (-not (Test-Path $nax)) { throw "nax.exe was not produced at $nax" }
Write-Host '== nax version =='
& $nax --version
if ($LASTEXITCODE -ne 0) { throw 'nax.exe did not start; check that C:\msys64\ucrt64\bin is on PATH' }
Write-Host "pinned Nax $NaxTag is ready at $nax"
