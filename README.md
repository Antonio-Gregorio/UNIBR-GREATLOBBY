# Great Lobby

Lobbies grandes para UNDER NIGHT IN-BIRTH II Sys:Celes: até 6 mesas jogando ao mesmo tempo, host, fila ("quem ganha fica" opcional) ou desafios, torneios, assistir no meio da partida, chat e convites da Steam. As partidas são sempre casuais e não passam pelos servidores da Arc.

A interface é desenhada dentro do jogo com RmlUi (HTML/CSS) e abre no modo Network.

## Como o projeto é montado

O Great Lobby é um **addon nativo do UNI2 Improvement Mod (IM)**, de Zanaylo: `GreatLobby.dll`, que o IM carrega de `UNI2-IM\Addons\GreatLobby` (veja `addon/addon.ini`). Ele não troca o `dinput8.dll`.

Tudo o que o Great Lobby usa do IM passa pela API de addons (`AddonApi.h`). Ele precisa da **versão 3**, que acrescenta rede, assistir, mensagens entre mods, aceleração do espectador, teclado e o filtro de callbacks da Steam. Essa versão está em `patches/im-addon-api.patch` até entrar no IM oficial.

| Pasta | O que tem |
| --- | --- |
| `src/GreatLobby/` | o código do Great Lobby; `AddonMain.cpp` é a entrada do addon e `ImHost.cpp` liga o código à API do IM |
| `addon/` | o projeto da DLL (`GreatLobby.vcxproj`), `addon.ini`, `GreatLobby.def` e `sdk/AddonApi.h` |
| `addon/im/` | cabeçalhos com o formato dos do IM (implementados em `ImHost.cpp`) e alguns arquivos pequenos copiados do IM (offsets, PNG, leitura de vida, bloco da partida) |
| `resource/great-lobby/` | as telas (`.rml`/`.rcss`), fontes, rostos e o fundo |
| `depends/RmlUi`, `depends/freetype` | RmlUi 6.2 (só o Core, com o patch de maiúsculas Latin-1 em `ElementText.cpp`) e FreeType reduzido a TrueType (`ftmodule.h`), compilados dentro da DLL |
| `patches/im-addon-api.patch` | a API de addons v3 e as mudanças no IM por trás dela (assistir no meio, aceleração, teclado, filtro Steam) |
| `docs/` | `COMO-INSTALAR.txt` (vai no pacote) e a lista do que o Great Lobby precisa do IM |
| `scripts/` | build, instalação de teste, zip e atualização do patch |

## Compilar

Precisa do Visual Studio 2022 Build Tools (C++) e do git.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -WithIm
```

1. Compila o addon: `bin\GreatLobby.dll`.
2. Com `-WithIm`: clona o IM em `build\im-api` no commit fixado, aplica o patch e compila `bin\im\dinput8.dll`.

## Testar e distribuir

```powershell
powershell -ExecutionPolicy Bypass -File scripts\install-dev.ps1 -WithIm
```

Instala o addon em `UNI2-IM\Addons\GreatLobby` (feche o jogo antes). Com `-WithIm`, também troca o `dinput8.dll` do jogo pelo IM com a API v3; o anterior fica em `dinput8.dll.before-addon-api`.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\pack-zip.ps1 -WithIm
```

Gera `dist\GreatLobby-addon.zip` (uma pasta `GreatLobby/`, pronta para o importador do UNI2ModLoader) e, com `-WithIm`, `dist\IM-addon-api.zip`. Os caminhos usam `/`, para abrir certo no Linux.

## Mexer na API do IM

1. Edite o arquivo dentro de `build\im-api`.
2. Rode `scripts\update-patch.ps1`.
3. O patch é reescrito. O próximo build parte do IM limpo e reaplica tudo.

Se `AddonApi.h` mudar, copie-o também para `addon\sdk\AddonApi.h`. Campos novos vão sempre no fim de `Uni2AddonHost`, com a versão aumentada.
