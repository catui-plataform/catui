# Mods do CATui: botões e sons

Dá para trocar duas coisas do CATui pelos seus arquivos:

- **Ícones**: as figuras dos botões dos controles e das teclas que aparecem na tela.
- **Sons**: os sons da interface e a música.

Tudo fica em **ajustes > interface > catui customs**, nas páginas **ícones** e **sons**.

English: [mods.md](mods.md)

O CATui já vem com três pacotes de botões: **Kenney Pixel** (o padrão, em pixel art), **Kenney** e **Xelu**.

## O jeito rápido

**Usar um pacote pronto da internet**

1. Baixe o ZIP do pacote. Não precisa abrir nem renomear nada.
2. No CATui, abra **ícones** (ou **sons**) e escolha **trazer um zip**. Também dá para soltar o ZIP na janela, com essa página aberta.
3. Pronto: o pacote entra em uso na hora. Em **pacote**, esquerda e direita trocam entre os que você tem.

Se o pacote já está aberto numa pasta, use **trazer uma pasta**.

**Trocar um só**

Na mesma página, vá até o botão ou o som que quer trocar. Tudo se faz ali, na própria linha:

| | Teclado | Controle (Xbox) |
|---|---|---|
| **trocar**: escolher o seu arquivo, com qualquer nome | Enter | A |
| **ouvir** (nos sons) | N | X |
| **tirar o meu**: voltar ao do pacote em uso | F | Y |

Também dá para soltar o arquivo na janela: ele troca o que está em foco. Os botões ficam separados por aparelho: teclado, Xbox, PlayStation e Nintendo.

O que você troca um por um vale por cima de qualquer pacote.

## Montar um pacote

Um pacote é uma pasta (ou um ZIP dela) com arquivos. **O nome do arquivo diz o que ele substitui.** Só ponha o que quer mudar: o que faltar continua sendo o do CATui.

Um pacote de botões:

    meus-botoes/
        pack.json            (opcional)
        xbox_a.png
        xbox_b.png
        playstation_cross.png
        key_return.png

Um pacote de sons:

    meus-sons/
        pack.json            (opcional)
        nav.wav
        ok.ogg
        back.mp3
        home.ogg

O CATui mostra o nome de cada arquivo embaixo do nome do botão ou do som. A lista completa está mais abaixo.

Use sempre letras minúsculas, sem espaço nem acento. Botões e sons vão em pacotes separados.

### pack.json

Diz o nome do pacote e quem fez. Sem ele, o nome é o do ZIP ou da pasta.

    {
      "name": "Meus Botões",
      "by": "Seu nome",
      "license": "CC0"
    }

Um arquivo `license.txt` ou `credits.txt` dentro do pacote é guardado junto.

## Botões e teclas

O nome é sempre `aparelho_botão.png`.

**Formato**

| | |
|---|---|
| Tipo | PNG com fundo transparente (JPG e BMP também servem, sem transparência) |
| Tamanho ideal | 128 x 128 pixels, até 8 MB |
| Pixel art | arquivo com até 32 pixels de altura: os pixels ficam quadrados, como no CATui |
| Outros estilos | mais de 32 pixels de altura: aparece liso, na resolução da tela |
| Cores | teste no tema claro e no escuro: uma figura toda branca some no claro. Um contorno resolve |
| Margem | deixe um pouco de ar em volta e use o mesmo quadro em todos, assim os tamanhos combinam |

O botão apertado é feito pelo CATui: não precisa de uma segunda figura.

**Controles**

| Botão | Xbox | PlayStation | Nintendo |
|---|---|---|---|
| de baixo | `xbox_a` | `playstation_cross` | `nintendo_b` |
| da direita | `xbox_b` | `playstation_circle` | `nintendo_a` |
| da esquerda | `xbox_x` | `playstation_square` | `nintendo_y` |
| de cima | `xbox_y` | `playstation_triangle` | `nintendo_x` |
| ombro esquerdo | `xbox_lb` | `playstation_l1` | `nintendo_l` |
| ombro direito | `xbox_rb` | `playstation_r1` | `nintendo_r` |
| gatilho esquerdo | `xbox_lt` | `playstation_l2` | `nintendo_zl` |
| gatilho direito | `xbox_rt` | `playstation_r2` | `nintendo_zr` |
| apertar o analógico esquerdo | `xbox_ls` | `playstation_l3` | `nintendo_ls` |
| apertar o analógico direito | `xbox_rs` | `playstation_r3` | `nintendo_rs` |
| start | `xbox_menu` | `playstation_options` | `nintendo_plus` |
| select | `xbox_view` | `playstation_share` | `nintendo_minus` |
| home | `xbox_xbox` | `playstation_ps` | `nintendo_home` |
| direcional para cima | `xbox_dpad_up` | `playstation_dpad_up` | `nintendo_dpad_up` |
| direcional para baixo | `xbox_dpad_down` | `playstation_dpad_down` | `nintendo_dpad_down` |
| direcional para a esquerda | `xbox_dpad_left` | `playstation_dpad_left` | `nintendo_dpad_left` |
| direcional para a direita | `xbox_dpad_right` | `playstation_dpad_right` | `nintendo_dpad_right` |
| direcional, esquerda e direita | `xbox_dpad_horizontal` | `playstation_dpad_horizontal` | `nintendo_dpad_horizontal` |
| direcional, cima e baixo | `xbox_dpad_vertical` | `playstation_dpad_vertical` | `nintendo_dpad_vertical` |

Os dois últimos aparecem onde os dois lados mudam uma opção.

**Teclado**

As que o CATui mostra nas telas, que valem mais a pena:

| Tecla | Arquivo | Tecla | Arquivo |
|---|---|---|---|
| setas | `key_up` `key_down` `key_left` `key_right` | Home | `key_home` |
| Enter | `key_return` | Page Up | `key_pageup` |
| Backspace | `key_backspace` | Page Down | `key_pagedown` |
| Espaço | `key_space` | letras | `key_q` `key_e` `key_f` `key_n` |

As outras aparecem ao escolher os botões de um jogo:

- letras e números: `key_a` a `key_z`, `key_0` a `key_9`
- funções: `key_f1` a `key_f12`
- `key_escape`, `key_tab`, `key_delete`, `key_insert`, `key_end`, `key_keypad_enter`
- `key_left_shift`, `key_left_ctrl`, `key_left_alt`

## Sons e música

**Formato**

| | |
|---|---|
| Tipo | WAV, OGG (Vorbis) ou MP3 |
| Tamanho | até 64 MB |
| Sons da interface | curtos: depois de 12 segundos o som é cortado, sumindo aos poucos |
| Música | de qualquer duração; toca em volta, então o fim deve emendar no começo |

**Botões**

| Arquivo | Quando toca |
|---|---|
| `nav` | o foco vai de um lugar a outro |
| `ok` | confirmar |
| `back` | voltar, e o que não dá para fazer |
| `open` | um menu ou uma janela que abre |
| `page` | trocar de página ou de aba |

**Novidades**

| Arquivo | Quando toca |
|---|---|
| `notice` | uma notificação do CATui |
| `friend` | uma mensagem ou um convite |
| `alert` | algo que precisa de atenção |
| `achievement` | uma conquista |
| `mastery` | um jogo completo |
| `levelup` | o perfil sobe de nível |

**Momentos**

| Arquivo | Quando toca |
|---|---|
| `profile` | entrar num perfil |
| `launch` | abrir um jogo |
| `flash` | guardar um enquadramento |

**Música**

| Arquivo | Onde toca |
|---|---|
| `home` | na home, na biblioteca e nos ajustes |

A abertura do CATui e as animações do gato não se trocam.

O volume de cada parte continua em **ajustes > áudio**.

## Pacotes feitos para outras coisas

Ao trazer um ZIP ou uma pasta, o CATui procura também os nomes mais comuns e guarda cada arquivo com o nome certo. O pacote original não muda. Subpastas não são problema.

Testados:

| Pacote | O que traz |
|---|---|
| [Input Prompts, do Kenney](https://kenney.nl/assets/input-prompts) (CC0, já vem no CATui) | teclado, Xbox e Nintendo |
| [Free Controller & Key Prompts, do Xelu](https://thoseawesomeguys.com/prompts/) (CC0, já vem no CATui) | teclado, Xbox, PlayStation e Nintendo |
| [Interface Sounds, do Kenney](https://kenney.nl/assets/interface-sounds) (CC0) | sons de botões |

O que ele entende, além dos nomes deste guia:

- **Aparelho** no nome do arquivo ou da pasta: `xbox`, `ps4`, `ps5`, `playstation`, `switch`, `nintendo`, `keyboard`, `key`.
- **Botões**: por exemplo `xbox_button_color_a`, `PS5_Cross`, `Switch_LB`, `Enter_Key_Light`, `keyboard_arrow_up`.
- **Sons**: por exemplo `click`, `select` ou `confirmation` para `ok`; `hover`, `cursor` ou `tick` para `nav`; `cancel` ou `close` para `back`; `error` para `alert`; `bgm` ou `music` para `home`. Um número no fim (`click_001`) não atrapalha: o primeiro é usado.

Se há mais de uma versão da mesma tecla, ele prefere a clara à escura, a maior à menor e a cheia à de contorno.

Nos sons a escolha é um palpite: ouça e troque um por um o que não combinar.

## Uma folha só (avançado)

Botões em pixel art podem vir todos numa imagem, cortada em quadros iguais. O `pack.json` diz onde está cada um:

    {
      "name": "Minha folha",
      "image": "folha.png",
      "tile": 16,
      "glyphs": {
        "xbox:a": 4,
        "key:return": [16, 2, 1]
      }
    }

- `tile`: o lado de cada quadro, em pixels.
- Um número é o quadro, contado da esquerda para a direita e de cima para baixo, a partir do 0.
- `[quadro, colunas, linhas]` junta vários, para uma tecla larga.
- Aqui o nome leva `:` no lugar do primeiro `_`: `xbox:a`, `key:left_shift`.

## Onde os arquivos ficam

| | Linux | Windows |
|---|---|---|
| pacotes de botões | `~/.local/share/catui2/inputs/<pacote>` | `%LOCALAPPDATA%\catui2\inputs\<pacote>` |
| pacotes de sons | `~/.local/share/catui2/sounds/<pacote>` | `%LOCALAPPDATA%\catui2\sounds\<pacote>` |
| trocados um por um | `mods/inputs` e `mods/sounds`, na pasta de dados do perfil | o mesmo |

A pasta de dados do perfil é `catui2/profiles/<perfil>`, ou a própria `catui2` para quem já jogava antes de existirem perfis.

Os pacotes servem a todos os perfis, e cada perfil escolhe o seu. O que é trocado um por um é só daquele perfil.

Para apagar um pacote que você trouxe, deixe-o em uso e escolha **apagar**, no fim da página. Os que vêm com o CATui não se apagam.

Uma pasta posta ali à mão também aparece em **pacote**, desde que os arquivos tenham os nomes deste guia. Se mexer nos arquivos de um pacote em uso, troque de pacote e volte, ou abra o CATui de novo.

## Se algo não deu certo

| O que aparece | O que fazer |
|---|---|
| "não achei botões conhecidos nele" | os nomes não foram entendidos: renomeie como neste guia. SVG não serve, só PNG, JPG e BMP |
| "não achei sons conhecidos nele" | o mesmo, com WAV, OGG ou MP3 |
| "não deu pra ler esse pacote" | o ZIP está quebrado ou tem senha. RAR e 7z não servem: abra e use **trazer uma pasta** |
| "isso não é um som que dá pra ler" | converta para WAV, MP3 ou OGG Vorbis (OGG Opus não serve) |
| um botão continua o antigo | o pacote não tem aquele botão: troque só ele, em **um por um** |
| quero tudo como antes | em **pacote**, volte para **Kenney Pixel** (botões) ou **do catui** (sons); nos trocados, **tirar o meu** |

## Antes de compartilhar

Só ponha no pacote o que você fez ou pode distribuir, e diga a licença no `pack.json`.
