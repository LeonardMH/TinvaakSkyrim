# Render the synthetic clips listed in a harness manifest with Windows' built-in voices.
# Usage: pwsh tools/synth_clips.ps1 [-Manifest tests/harness/synthetic.json] [-Force]
param(
    [string]$Manifest = "$PSScriptRoot/../tests/harness/synthetic.json",
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech

$manifestPath = (Resolve-Path $Manifest).Path
$base = Split-Path $manifestPath -Parent
$data = Get-Content $manifestPath -Raw | ConvertFrom-Json

$synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
$installed = $synth.GetInstalledVoices() | ForEach-Object { $_.VoiceInfo.Name }
$format = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)

$made = 0; $skipped = 0
foreach ($clip in $data.clips) {
    $out = Join-Path $base $clip.file
    if ((Test-Path $out) -and -not $Force) { $skipped++; continue }
    $voice = $clip.voice
    if ($installed -notcontains $voice) { $voice = $installed[0] }
    New-Item -ItemType Directory -Force (Split-Path $out -Parent) | Out-Null
    $synth.SelectVoice($voice)
    $synth.Rate = [int]$clip.rate
    $synth.SetOutputToWaveFile($out, $format)
    $synth.Speak($clip.text)
    $synth.SetOutputToNull()
    $made++
}
$synth.Dispose()
Write-Output "rendered $made clips, $skipped already present"
