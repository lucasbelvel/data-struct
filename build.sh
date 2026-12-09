#!/usr/bin/env bash
set -e

if ! command -v em++ >/dev/null 2>&1; then
  if [ -f "$HOME/emsdk/emsdk_env.sh" ]; then
    source "$HOME/emsdk/emsdk_env.sh"
  else
    echo "Instalando Emscripten SDK en $HOME/emsdk (solo la primera vez)..."
    git clone --depth 1 https://github.com/emscripten-core/emsdk.git "$HOME/emsdk"
    cd "$HOME/emsdk"
    ./emsdk install latest
    ./emsdk activate latest
    source ./emsdk_env.sh
    cd - >/dev/null
  fi
fi

echo "Compilando motor C++17 a WebAssembly..."
em++ -O3 -std=c++17 src/wasm/bindings.cpp -o web/engine.js \
  -s WASM=1 \
  -s ALLOW_MEMORY_GROWTH=1 \
  -s EXPORTED_RUNTIME_METHODS='["HEAPU8","HEAPU32","HEAP32"]'

echo "Compilacion exitosa. Iniciando servidor en http://localhost:8080 ..."
python3 -m http.server 8080 --directory web
