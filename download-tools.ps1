param(
  [switch]$Force,
  [ValidateSet('x64','x86','arm64')]
  [string]$Arch = 'x64'
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$toolsDir = Join-Path $PSScriptRoot 'tools'
New-Item -ItemType Directory -Force -Path $toolsDir | Out-Null

$ytdlpUrls = @{
  'x64'   = 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe'
  'x86'   = 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_x86.exe'
  'arm64' = 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_win_arm64.exe'
}

# yt-dlp/FFmpeg-Builds provides win32/win64/winarm64 builds (good match for this project).
$ffmpegUrls = @{
  'x64' = @(
    'https://github.com/yt-dlp/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip',
    'https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip',
    'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip'
  )
  'x86' = @(
    'https://github.com/yt-dlp/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win32-gpl.zip'
  )
  'arm64' = @(
    'https://github.com/yt-dlp/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-winarm64-gpl.zip',
    'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-winarm64-gpl.zip'
  )
}

function Need($name) {
  return $Force -or -not (Test-Path (Join-Path $toolsDir $name))
}

if (Need 'yt-dlp.exe') {
  $url = $ytdlpUrls[$Arch]
  Write-Host "Downloading yt-dlp ($Arch) ..."
  Invoke-WebRequest -Uri $url -OutFile (Join-Path $toolsDir 'yt-dlp.exe') -UseBasicParsing
} else {
  Write-Host 'yt-dlp.exe is already there.'
}

if (Need 'ffmpeg.exe') {
  $work = Join-Path ([IO.Path]::GetTempPath()) ('zyx-ffmpeg-' + [guid]::NewGuid().ToString('N'))
  New-Item -ItemType Directory -Force -Path $work | Out-Null
  $zip = Join-Path $work 'ffmpeg.zip'
  $done = $false

  foreach ($url in $ffmpegUrls[$Arch]) {
    try {
      Write-Host "Downloading ffmpeg ($Arch) from $(([Uri]$url).Host) ..."
      Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
      $done = $true
      break
    } catch {
      Write-Host "That source failed, trying the next one. ($($_.Exception.Message))"
    }
  }

  if (-not $done) {
    Remove-Item -Recurse -Force $work
    throw "Could not download ffmpeg for $Arch. Check your internet connection and try again."
  }

  Write-Host 'Unpacking ...'
  $extracted = Join-Path $work 'out'
  Expand-Archive -LiteralPath $zip -DestinationPath $extracted -Force

  $found = Get-ChildItem -Path $extracted -Recurse -Filter 'ffmpeg.exe' | Select-Object -First 1
  if (-not $found) { throw 'ffmpeg.exe was not inside the download.' }
  Copy-Item -Path $found.FullName -Destination (Join-Path $toolsDir 'ffmpeg.exe') -Force

  Remove-Item -Recurse -Force $work
} else {
  Write-Host 'ffmpeg.exe is already there.'
}

Write-Host ''
Write-Host "All tools are ready in the tools folder. ($Arch)"
