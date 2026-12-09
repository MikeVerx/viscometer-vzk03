#requires -Version 7.4
[CmdletBinding(DefaultParameterSetName = 'PublicKey')]
param(
    [Parameter(Mandatory, ParameterSetName = 'PublicKey')]
    [switch] $PublicKeyOnly,

    [Parameter(Mandatory, ParameterSetName = 'Sign')]
    [string] $ManifestPath,

    [Parameter(Mandatory, ParameterSetName = 'Sign')]
    [string] $ImagePath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (-not $IsWindows) {
    throw 'This command requires Windows and the current user CNG key VZK03-Firmware-Signing.'
}

$provider = [System.Security.Cryptography.CngProvider]::MicrosoftSoftwareKeyStorageProvider
$key = [System.Security.Cryptography.CngKey]::Open('VZK03-Firmware-Signing', $provider)
try {
    $ecdsa = [System.Security.Cryptography.ECDsaCng]::new($key)
    try {
        $publicDer = $ecdsa.ExportSubjectPublicKeyInfo()
        $prefix = '3059301306072A8648CE3D020106082A8648CE3D03010703420004'
        if ($publicDer.Length -ne 91 -or -not [Convert]::ToHexString($publicDer).StartsWith($prefix)) {
            throw 'The named key must be ECDSA P-256 with an uncompressed public point.'
        }
        if ($PublicKeyOnly) {
            'VZK03_PUBLIC_KEY=' + [Convert]::ToBase64String($publicDer)
            return
        }

        $manifest = (Get-Item -LiteralPath $ManifestPath).FullName
        if ([IO.Path]::GetFileName($manifest) -cne 'manifest.txt') {
            throw 'Expected a file named manifest.txt.'
        }
        $image = Get-Item -LiteralPath $ImagePath
        $bytes = [IO.File]::ReadAllBytes($manifest)
        if ($bytes.Length -gt 200) { throw 'The manifest exceeds 200 bytes.' }
        $text = [Text.UTF8Encoding]::new($false, $true).GetString($bytes)
        $pattern = '\A((?:0|[1-9][0-9]{0,2})\.(?:0|[1-9][0-9]{0,2})\.(?:0|[1-9][0-9]{0,2}))\n([1-9][0-9]{0,6})\n([a-f0-9]{64})\nvzk03-esp32-tmc2209-4m\n\z'
        $match = [regex]::Match($text, $pattern)
        if (-not $match.Success) { throw 'Expected the exact four-line LF manifest for ESP32/TMC2209 4 MB.' }
        $version = $match.Groups[1].Value
        $length = [long] $match.Groups[2].Value
        if ($length -lt 65536 -or $length -gt 0x1f0000 -or $image.Length -ne $length -or
            $image.Name -cne "vzk03-$version.bin") {
            throw 'Image name or size does not match the manifest.'
        }
        $digest = (Get-FileHash -LiteralPath $image.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($digest -cne $match.Groups[3].Value) { throw 'Image SHA-256 does not match the manifest.' }

        $hash = [System.Security.Cryptography.HashAlgorithmName]::SHA256
        $format = [System.Security.Cryptography.DSASignatureFormat]::Rfc3279DerSequence
        $signature = $ecdsa.SignData($bytes, $hash, $format)
        if (-not $ecdsa.VerifyData($bytes, $signature, $hash, $format)) {
            throw 'Signature self-verification failed.'
        }
        $destination = Join-Path ([IO.Path]::GetDirectoryName($manifest)) 'manifest.sig'
        $file = [IO.File]::Open($destination, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
        try { $file.Write($signature, 0, $signature.Length) }
        finally { $file.Dispose() }
        Get-Item -LiteralPath $destination
    }
    finally { $ecdsa.Dispose() }
}
finally { $key.Dispose() }
