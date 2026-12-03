# Strumenti del progetto, tutti dentro questa cartella (niente installazioni nel resto del PC).
#
#   .\strumenti.ps1 installa   crea .venv con ESPHome e il compilatore Zig (una volta sola)
#   .\strumenti.ps1 prove      compila ed esegue le prove della logica (test\test_logica.cpp)
#   .\strumenti.ps1 stress     prova di resistenza della logica: mesi simulati con eventi casuali
#   .\strumenti.ps1 config     controlla firmware\termostato.yaml
#   .\strumenti.ps1 compila    compila il firmware
#   .\strumenti.ps1 carica     compila e carica sulla centralina (USB o Wi-Fi)
#   .\strumenti.ps1 log        mostra i messaggi della centralina
#   .\strumenti.ps1 finta [--banco]   finta centralina sul PC con la logica vera (http://localhost:8080)
#   .\strumenti.ps1 carico [url utente]  prova di carico via HTTP (finta centralina o centralina vera)
# Banco di prova (firmware\banco.yaml, MAI collegato alla caldaia):
#   .\strumenti.ps1 compila-banco | carica-banco | log-banco
#   .\strumenti.ps1 banco [url utente] [--solo a,b] [--contatto]   scenari automatici
param([Parameter(Mandatory = $true)][ValidateSet('installa', 'prove', 'stress', 'config', 'compila', 'carica', 'log',
        'finta', 'carico', 'compila-banco', 'carica-banco', 'log-banco', 'banco')][string]$azione,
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
$banco = Join-Path $radice 'firmware\banco.yaml'

function Compila-Prova([string]$nome, [string]$opzioni) {
  $exe = Join-Path $radice "test\$nome.exe"
  & $py -m ziglang c++ -std=c++17 -Wall -Wextra $opzioni.Split(' ') -o $exe (Join-Path $radice "test\$nome.cpp")
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  return $exe
}

switch ($azione) {
  'installa' {
    python -m venv (Join-Path $radice '.venv')
    & $py -m pip install --disable-pip-version-check esphome ziglang
  }
  'prove' { & (Compila-Prova 'test_logica' '-O1'); exit $LASTEXITCODE }
  'stress' { & (Compila-Prova 'stress_logica' '-O2 -fsanitize=undefined -fsanitize-trap=undefined'); exit $LASTEXITCODE }
  'config' { & $py -m esphome config $yaml }
  'compila' { & $py -m esphome compile $yaml }
  'carica' { & $py -m esphome run $yaml }
  'log' { & $py -m esphome logs $yaml }
  'finta' {
    Compila-Prova 'ponte_logica' '-O1' | Out-Null
    & $py (Join-Path $radice 'test\finta_centralina.py') @resto
  }
  'carico' { & $py (Join-Path $radice 'test\carico.py') @resto; exit $LASTEXITCODE }
  'compila-banco' { & $py -m esphome compile $banco }
  'carica-banco' { & $py -m esphome run $banco }
  'log-banco' { & $py -m esphome logs $banco }
  'banco' { & $py (Join-Path $radice 'test\banco.py') @resto; exit $LASTEXITCODE }
}
