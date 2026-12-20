param(
    [Parameter(Mandatory)][string]$Path,
    [Parameter(Mandatory)][string]$Version
)
$ErrorActionPreference = 'Stop'
if ($Path.EndsWith('.msi')) {
    $installer = New-Object -ComObject WindowsInstaller.Installer
    $db = $installer.OpenDatabase($Path, 0)
    function Get-RivuloMsiProperty([string]$Name) {
        $view = $db.OpenView("SELECT ``Value`` FROM ``Property`` WHERE ``Property``='$Name'")
        $view.Execute()
        $view.Fetch().StringData(1)
    }
    $product = Get-RivuloMsiProperty 'ProductName'
    $actual = Get-RivuloMsiProperty 'ProductVersion'
} else {
    $info = (Get-Item -LiteralPath $Path).VersionInfo
    $product = $info.ProductName
    $actual = $info.ProductVersion
}
if ($product -ne 'Rivulo' -or $actual -ne $Version) {
    throw "Unexpected product or version on $Path"
}
$signature = Get-AuthenticodeSignature -LiteralPath $Path
if ($signature.Status -ne 'Valid' -or $signature.SignatureType -ne 'Authenticode' -or
    $null -eq $signature.TimeStamperCertificate) {
    throw "Expected a valid timestamped Authenticode signature on $Path (status $($signature.Status))"
}
$publisher = $signature.SignerCertificate.GetNameInfo('SimpleName', $false)
if ([string]::IsNullOrWhiteSpace($env:SIGNPATH_PUBLISHER) -or $publisher -cne $env:SIGNPATH_PUBLISHER) {
    throw "Unexpected publisher on $Path"
}
Write-Output "Verified $product $actual ($publisher) on $Path"
