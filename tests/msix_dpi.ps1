# Run in x64 PowerShell with the signed package installed and its main window open.
param([Parameter(Mandatory)][string]$Package)
$ErrorActionPreference = 'Stop'
$app = Get-AppxPackage -Name farna.Rivulo
$installed = Join-Path $app.InstallLocation 'rivulo.exe'
$processes = @(Get-Process rivulo | Where-Object { $_.Path -eq $installed -and $_.MainWindowHandle })
if ($processes.Count -ne 1) { throw 'Expected one packaged Rivulo window' }
$process = $processes[0]
$kit = 'C:\Program Files (x86)\Windows Kits\10\App Certification Kit'
$assembly = [Reflection.Assembly]::LoadFrom("$kit\microsoft.windows.softwarelogo.binaryinfo.interop.dll")
$binaryInfo = $assembly.GetType('Microsoft.Windows.SoftwareLogo.BinaryInfo.Interop.BinaryInfoClass', $true)

function Read-KitDpi([string]$Path) {
    $component = [Activator]::CreateInstance($binaryInfo)
    $binaryInfo.GetMethod('LoadBinary').Invoke($component, @($Path))
    try {
        $binaryInfo.GetMethod('IsPerMonitorV2DPIAwarenessSet').Invoke($component, $null)
    } catch {
        'HRESULT 0x{0:X8}' -f $_.Exception.GetBaseException().HResult
    } finally {
        $binaryInfo.GetMethod('UnloadBinary').Invoke($component, $null)
    }
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
$copy = Join-Path ([IO.Path]::GetTempPath()) ("rivulo-" + [guid]::NewGuid() + ".exe")
$zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $Package).Path)
try {
    [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry('rivulo.exe'), $copy)
    $hash = (Get-FileHash -LiteralPath $copy).Hash
    if ($hash -ne (Get-FileHash -LiteralPath $installed).Hash) { throw 'Installed image mismatch' }
    "Identical SHA256 $hash"
    "Kit BinaryInfo IsPerMonitorV2DPIAwarenessSet (installed) $(Read-KitDpi $installed)"
    "Kit BinaryInfo IsPerMonitorV2DPIAwarenessSet (extracted) $(Read-KitDpi $copy)"
} finally {
    $zip.Dispose()
    Remove-Item -LiteralPath $copy -ErrorAction SilentlyContinue
}

if (-not ('RivuloWindowDpi' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class RivuloWindowDpi {
    [DllImport("user32.dll")] public static extern IntPtr GetDpiAwarenessContextForProcess(IntPtr process);
    [DllImport("user32.dll")] public static extern IntPtr GetWindowDpiAwarenessContext(IntPtr window);
    [DllImport("user32.dll")] public static extern bool AreDpiAwarenessContextsEqual(IntPtr a, IntPtr b);
}
'@
}
$procContext = [RivuloWindowDpi]::GetDpiAwarenessContextForProcess($process.Handle)
$windowContext = [RivuloWindowDpi]::GetWindowDpiAwarenessContext($process.MainWindowHandle)
foreach ($context in $procContext, $windowContext) {
    if (![RivuloWindowDpi]::AreDpiAwarenessContextsEqual($context, [IntPtr](-4))) {
        throw 'Expected DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2'
    }
}
'PASS installed process and main window are PerMonitorV2'
