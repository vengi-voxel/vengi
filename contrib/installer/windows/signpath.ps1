param([switch]$Prepare, [switch]$Release)

$ErrorActionPreference = 'Stop'
$files = @(
    'voxedit-install/voxedit/vengi-voxedit.exe'
    'voxconvert-install/voxconvert/vengi-voxconvert.exe'
    'voxconvert-install/voxconvert/vengi-voxconvertui.exe'
    'palconvert-install/palconvert/vengi-palconvert.exe'
    'thumbnailer-install/thumbnailer/vengi-thumbnailer.exe'
    'thumbnailer-install/vengi-voxelthumb.dll'
)

if ($Prepare) {
    New-Item -ItemType Directory unsigned | Out-Null
    $version = (Get-Item $files[0]).VersionInfo.ProductVersion
    if ($version -notmatch '^\d+\.\d+\.\d+\.\d+$') {
        throw "Unexpected product version: $version"
    }
    foreach ($path in $files) {
        $file = Get-Item $path
        $info = $file.VersionInfo
        if ($info.OriginalFilename -ne $file.Name -or $info.ProductName -ne 'vengi' -or
            $info.ProductVersion -ne $version -or $info.FileVersion -ne $version) {
            throw "Unexpected version information for $path"
        }
        Copy-Item $path unsigned/
    }
    "version=$version" >> $env:GITHUB_OUTPUT
    return
}

$testCertificate = '374BB99C32154BE77566545DD1229A1058FC8587'
foreach ($path in $files) {
    $signed = Join-Path signed (Split-Path $path -Leaf)
    $signature = Get-AuthenticodeSignature $signed
    $isTest = $signature.SignerCertificate.Thumbprint -eq $testCertificate
    if ($Release) {
        if (!$signature.SignerCertificate -or $isTest -or $signature.Status -ne 'Valid') {
            throw "Invalid release signature for $path"
        }
        Copy-Item $signed $path -Force
    } elseif (!$isTest -or $signature.Status -notin 'Valid', 'NotTrusted', 'UnknownError') {
        throw "Unexpected test signature for $path"
    }
}
