# Windows PowerShell 5.1. Keep the UTF-8 BOM for Windows PowerShell.
param([switch]$NoBrowser)

$ErrorActionPreference = 'Stop'
$page = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot 'index.html'))

function Open-AudioPlayer([string]$url) {
    foreach ($exe in 'Microsoft\Edge\Application\msedge.exe', 'Google\Chrome\Application\chrome.exe') {
        foreach ($root in ${env:ProgramFiles(x86)}, $env:ProgramFiles, $env:LOCALAPPDATA) {
            if (-not $root) { continue }
            $path = Join-Path $root $exe
            if (Test-Path -LiteralPath $path -PathType Leaf) {
                try {
                    Start-Process -FilePath $path -ArgumentList $url
                    return
                } catch { Write-Warning $_.Exception.Message }
            }
        }
    }
    Write-Host 'Copy the address above and open it in Edge or Chrome.'
}

function Send-PlayerPage([Net.Sockets.TcpClient]$client, [int]$port) {
    $stream = $client.GetStream()
    $stream.WriteTimeout = 2000
    # Limit both partial requests and speculative browser connections.
    $buffer = [byte[]]::new(16384)
    $size = 0
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $remaining = 1000 - $timer.ElapsedMilliseconds
        if ($remaining -le 0 -or $size -ge $buffer.Length) { return }
        $stream.ReadTimeout = $remaining
        $count = $stream.Read($buffer, $size, $buffer.Length - $size)
        if ($count -eq 0) { return }
        $size += $count
        $request = [Text.Encoding]::ASCII.GetString($buffer, 0, $size)
    } until ($request.Contains("`r`n`r`n"))

    # Never resolve a request path on disk. Only serve the preloaded player.
    $lines = ($request -split "`r`n`r`n", 2)[0] -split "`r`n"
    $status = '404 Not Found'
    $length = 0
    if ($lines -contains "Host: 127.0.0.1:$port" -and
        $lines[0] -cmatch '^(GET|HEAD) /(?:index\.html)? HTTP/1\.[01]$') {
        $status = '200 OK'
        $length = $page.Length
    }
    $headers = "HTTP/1.1 $status`r`nContent-Type: text/html; charset=utf-8`r`n" +
        "Content-Length: $length`r`nCache-Control: no-store`r`nConnection: close`r`n" +
        "X-Frame-Options: DENY`r`nX-Content-Type-Options: nosniff`r`n`r`n"
    $bytes = [Text.Encoding]::ASCII.GetBytes($headers)
    $stream.Write($bytes, 0, $bytes.Length)
    if ($length -gt 0 -and $lines[0].StartsWith('GET ')) {
        $stream.Write($page, 0, $length)
    }
}

# Reuse the origin for device permissions when possible. Let the OS choose a
# free port if another instance already owns the usual one.
foreach ($port in 17652, 0) {
    $server = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, $port)
    $server.ExclusiveAddressUse = $true
    try {
        $server.Start(8)
        break
    } catch [Net.Sockets.SocketException] {
        $server.Stop()
        if ($port -eq 0) { throw }
    }
}

try {
    $port = $server.LocalEndpoint.Port
    $url = "http://127.0.0.1:$port/"
    Write-Host "SlashVibe Audio    $url"
    Write-Host 'Keep this window open to reload the player. Close it or press Ctrl+C to stop the local server.'
    if (-not $NoBrowser) { Open-AudioPlayer $url }
    while ($true) {
        if (-not $server.Pending()) {
            Start-Sleep -Milliseconds 80
            continue
        }
        $client = $server.AcceptTcpClient()
        try {
            Send-PlayerPage $client $port
        } catch [IO.IOException], [Net.Sockets.SocketException] {
            # Preconnect timed out or the tab disconnected.
        } catch {
            Write-Warning $_.Exception.Message
        } finally {
            $client.Close()
        }
    }
} finally {
    $server.Stop()
}
