# Strumenti del progetto, tutti dentro questa cartella (niente installazioni nel resto del PC).
#
#   .\strumenti.ps1 installa   crea .venv con ESPHome e il compilatore Zig (una volta sola)
#   .\strumenti.ps1 prove      compila ed esegue le prove della logica (test\test_logica.cpp)
#   .\strumenti.ps1 stress     prova di resistenza della logica: mesi simulati con eventi casuali
#   .\strumenti.ps1 config    controlla firmware\termostato.yaml
#   .\strumenti.ps1 compila    compila il firmware
#   .\strumenti.ps1 carica     compila e carica sulla centralina (USB o Wi-Fi)
#   .\strumenti.ps1 log        mostra i messaggi della centralina
#   .\strumenti.ps1 finta      finta centralina sul PC per provare la pagina (http://localhost:8080)
#   .\strumenti.ps1 carico [url utente]  prova di carico via HTTP (finta centralina o centralina vera)
param([Parameter(Mandatory = $true)][ValidateSet('installa', 'prove', 'stress', 'config', 'compila', 'carica', 'log', 'finta', 'carico')][string]$azione,
      [Parameter(ValueFromRemainingArguments = $true)][string[]]$resto)

$ErrorActionPreference = 'Stop'
$radice = $PSScriptRoot
$py = Join-Path $radice '.venv\Scripts\python.exe'
$env:PLATFORMIO_CORE_DIR = Join-Path $radice '.tools\platformio'
# ESPHome compila ESP-IDF con strumenti propri: senza queste variabili li mette in AppData
$env:ESPHOME_ESP_IDF_PREFIX = Join-Path $radice '.tools\idf'
$env:ESPHOME_PLATFORMIO_CCACHE_DIR = Join-Path $radice '.tools\platformio-ccache'
$env:ESPHOME_HOST_PREFIX = Join-Path $radice '.tools\host'
# ESP-IDF non funziona dalla shell MSYS/Git Bash
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
$env:PIP_CACHE_DIR = Join-Path $radice '.tools\pip-cache'
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $radice '.tools\zig-cache'
$env:ZIG_LOCAL_CACHE_DIR = $env:ZIG_GLOBAL_CACHE_DIR
$env:PYTHONIOENCODING = 'utf-8'
$yaml = Join-Path $radice 'firmware\termostato.yaml'

switch ($azione) {
  'installa' {
    python -m venv (Join-Path $radice '.venv')
    & $py -m pip install --disable-pip-version-check esphome ziglang
  }
  'prove' {
    $exe = Join-Path $radice 'test\test_logica.exe'
    & $py -m ziglang c++ -std=c++17 -O1 -Wall -Wextra -o $exe (Join-Path $radice 'test\test_logica.cpp')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $exe
    exit $LASTEXITCODE
  }
  'stress' {
    $exe = Join-Path $radice 'test\stress_logica.exe'
    & $py -m ziglang c++ -std=c++17 -O2 -Wall -Wextra -fsanitize=undefined -fsanitize-trap=undefined -o $exe (Join-Path $radice 'test\stress_logica.cpp')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $exe
    exit $LASTEXITCODE
  }
  'config' { & $py -m esphome config $yaml }
  'compila' { & $py -m esphome compile $yaml }
  'carica' { & $py -m esphome run $yaml }
  'log' { & $py -m esphome logs $yaml }
  'finta' { & $py (Join-Path $radice 'test\finta_centralina.py') }
  'carico' { & $py (Join-Path $radice 'test\carico.py') @resto; exit $LASTEXITCODE }
}
