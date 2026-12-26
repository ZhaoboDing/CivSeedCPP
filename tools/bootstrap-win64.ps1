# Optional, user-local build tools. No PATH or registry changes outside this shell.
$ErrorActionPreference = 'Stop'
$dest = Join-Path $PSScriptRoot '..\.tools'
New-Item -ItemType Directory -Force -Path $dest | Out-Null

function Install-CheckedArchive([string]$url, [string]$sha, [string]$exe) {
    $archive = Join-Path $dest ($url.Split('/')[-1])
    if (Test-Path -LiteralPath (Join-Path $dest $exe)) { return }
    if (!(Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive).Hash -ne $sha) {
        curl.exe -fsSL --retry 3 -o $archive $url
        if ($LASTEXITCODE) { throw "Download failed for $url" }
    }
    if ((Get-FileHash -LiteralPath $archive).Hash -ne $sha) { throw "SHA-256 mismatch for $archive" }
    tar.exe -xf $archive -C $dest
    if ($LASTEXITCODE) { throw "Extraction failed for $archive" }
}
Install-CheckedArchive 'https://files.pythonhosted.org/packages/18/58/909d6d99acb4e0886d0f660cf4e0fb26f586590e370b2e4ce7a10d06b145/cmake-3.31.6-py3-none-win_amd64.whl' 'bbaed969cef3c427f4f17591feb28db4ae595e3a4bbd45cb35522cee14df6a32' 'cmake\data\bin\cmake.exe'
Install-CheckedArchive 'https://files.pythonhosted.org/packages/5b/10/9b8fe9ac004847490cc7b54896124c01ce2d87d95dc60aabd0b8591addff/ninja-1.11.1.4-py3-none-win_amd64.whl' '4617b3c12ff64b611a7d93fd9e378275512bb36eff8babff7c83f5116b4f8d66' 'ninja-1.11.1.4.data\scripts\ninja.exe'
Install-CheckedArchive 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip' '3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797' 'llvm-mingw-20261215-ucrt-x86_64\bin\clang++.exe'
$env:PATH = "$dest\cmake\data\bin;$dest\ninja-1.11.1.4.data\scripts;$dest\llvm-mingw-20261215-ucrt-x86_64\bin;$env:PATH"
