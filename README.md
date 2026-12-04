# Great Lobby

Lobbies grandes para UNDER NIGHT IN-BIRTH II Sys:Celes: até 6 mesas jogando ao mesmo tempo, host, fila ("quem ganha fica" opcional) ou desafios, torneios, assistir no meio da partida, chat e convites da Steam. As partidas são sempre casuais e não passam pelos servidores da Arc.

A interface é desenhada dentro do jogo com RmlUi (HTML/CSS) e abre no modo Network.

## Como o projeto é montado

O Great Lobby é um **addon nativo do UNI2 Improvement Mod (IM)**, de Zanaylo: `GreatLobby.dll`, que o IM carrega de `UNI2-IM\Addons\GreatLobby` (veja `addon/addon.ini`). Ele não troca o `dinput8.dll`.

Tudo o que o Great Lobby usa do IM passa pela API de addons (`AddonApi.h`, **versão 5**, a partir do IM 1.0.2): montar a sessão da partida sem a Arc, assistir, aceleração do espectador, teclado e o filtro de callbacks de lobby da Steam. Lobbies Steam, mensagens entre jogadores (canal P2P próprio) e o estado da rede o addon faz sozinho.

| Pasta | O que tem |
| --- | --- |
| `src/GreatLobby/` | o código do Great Lobby; `AddonMain.cpp` é a entrada do addon e `ImHost.cpp` liga o código à API do IM |
| `addon/` | o projeto da DLL (`GreatLobby.vcxproj`), `addon.ini`, `GreatLobby.def` e `sdk/AddonApi.h` (cópia do IM oficial) |
| `addon/im/` | cabeçalhos com o formato dos do IM (implementados em `ImHost.cpp`) e alguns arquivos pequenos copiados do IM (offsets, PNG, leitura de vida, bloco da partida) |
| `resource/great-lobby/` | as telas (`.rml`/`.rcss`), fontes, rostos e o fundo |
| `depends/RmlUi`, `depends/freetype` | RmlUi 6.2 (só o Core, com o patch de maiúsculas Latin-1 em `ElementText.cpp`) e FreeType reduzido a TrueType (`ftmodule.h`), compilados dentro da DLL |
| `docs/` | `COMO-INSTALAR.txt` e a lista do que o Great Lobby precisa do IM |
| `scripts/` | build, instalação de teste e zip |

## Compilar

Precisa do Visual Studio 2022 Build Tools (C++).

```powershell
powershell -ExecutionPolicy Bypass -File scriptsuild.ps1
```

Gera `binGreatLobby.dll`.

## Testar e distribuir

```powershell
powershell -ExecutionPolicy Bypass -File scriptsinstall-dev.ps1
```

Instala o addon em `UNI2-IMAddonsGreatLobby` (feche o jogo antes). Não mexe no `dinput8.dll`.

```powershell
powershell -ExecutionPolicy Bypass -File scriptspack-zip.ps1
```

Gera `distGreatLobby-addon.zip` (uma pasta `GreatLobby/`, pronta para o importador do UNI2ModLoader). Os caminhos usam `/`, para abrir certo no Linux.

## Atualizar a API do IM

Quando o IM mudar `AddonApi.h`, copie o arquivo para `addonsdkAddonApi.h` e ajuste `ImHost.cpp`. Campos novos entram sempre no fim de `Uni2AddonHost`, com a versão aumentada.
