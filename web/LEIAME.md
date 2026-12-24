# Raze Duke3D no navegador

O mesmo jogo do repositório, compilado com o Emscripten para WebAssembly e
WebGL 2. Não precisa de servidor especial: o resultado é uma pasta de arquivos
estáticos.

## Jogar no Windows

1. Baixe o `raze-duke3d-web.zip` do Release e extraia.
2. Abra o `JOGAR.bat`. Ele serve o jogo só para o seu computador, em
   http://localhost:8017, e abre o navegador.
3. Escolha o seu `DUKE3D.GRP` e clique em Jogar. Clique na tela para prender o
   mouse. O Esc solta o mouse e abre o menu.

O GRP não vem junto e não é enviado para lugar nenhum: fica guardado no
navegador, assim como os saves e as configurações. Limpar os dados do site no
navegador apaga tudo isso.

## Publicar num site

Copie o conteúdo da pasta `site` para qualquer hospedagem com HTTPS. O servidor
precisa entregar `.wasm` como `application/wasm`. Vale ligar a compressão, que
reduz bastante o `raze.wasm`. **Não publique o `DUKE3D.GRP`**: ele tem direitos
autorais e cada jogador usa o seu.

## Personagens

A página lê o `personagens.def` e os `.glb` que ele cita, a partir do endereço
em `personagensUrl`, no `config.js`. O padrão é a pasta `personagens` ao lado da
página. Para testar sem publicar, use o botão "Usar uma pasta".

Diferente da versão de computador, o navegador **não** acessa o MongoDB nem o S3
com as chaves: tudo que a página recebe, o visitante também consegue ler. O
caminho é o site do jogo ter um endereço público que entregue o `personagens.def`
e os `.glb`, com as chaves guardadas no servidor dele. Se esse endereço for de
outro domínio, ele precisa liberar o acesso (CORS) para o domínio do jogo.

## Compilar

Em Linux, com `cmake`, `ninja`, `python3`, `curl` e um compilador C++:

    web/compilar.sh

O site sai em `build-web/site`. O workflow `web.yml` faz o mesmo no GitHub.

## O que muda em relação ao computador

- O vídeo é sempre o renderizador GLES, sem Vulkan e sem o OpenGL de desktop.
- Música em MIDI funciona, com o `raze.sf2`. Música em OGG ou MP3 (de mods) não.
- Não há jogo em rede nem efeitos de reverberação.
- Só o Duke Nukem 3D foi testado.

## Onde está cada coisa

- `compilar.sh`: a receita inteira, com as versões das bibliotecas.
- `web.cmake`: opções de link do Emscripten.
- `pagina/`: a página, o carregamento dos arquivos e os saves.
- `windows/`: o servidor local do `JOGAR.bat`.
- `ferramentas/`: compila as ferramentas do build para a máquina que compila.
- `glib-minima/`: o pouco da glib que o fluidsynth usa.

No código C++, as mudanças ficam dentro de `#ifdef __EMSCRIPTEN__`, com poucas
exceções que servem às duas versões.
