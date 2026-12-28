# LightTerm

En lättviktig terminal för Linux med flikar, delade paneler, sökning, teman och
inställningar. Terminalemuleringen är egen kod som bara använder Xlib och Xft –
inget GTK, inget VTE, inget skriptspråk. LightTerm kör som en enda process för
att hålla minnesanvändningen låg.

![Skärmbild av LightTerm](docs/skarmbild.png)

## Funktioner

- **Flikar** med stängningsknapp, ny flik och byte av flik.
- **Delade paneler** sida vid sida eller ovanför/under, med fokusnavigering.
- **Scrollback** med begränsad historik (5000 rader som standard).
- **Sökning** i terminalen med nästa/föregående träff, skiftlägeskänslighet och
  reguljära uttryck.
- **Klickbara länkar**: `Ctrl+klick` öppnar en webbadress eller filväg. OSC 8-länkar
  stöds. `Ctrl+Skift+U` visar snabblänkar – tryck på bokstaven vid länken för att
  öppna den.
- **Skalintegration** (OSC 7, OSC 133 och OSC 9;4): hoppa mellan kommandopromptar
  med `Alt+Page Up` / `Alt+Page Down`, kopiera senaste kommandots utdata med
  `Ctrl+Skift+O`, ärv katalogen för nya flikar och visa förlopp i flikens titel.
- **Synkroniserad skrivning** i delade paneler (`Ctrl+Skift+M`).
- **Flikstatus**: en punkt på flikar som fått ny utdata eller en klocka i
  bakgrunden.
- **Visa eller dölj fönstret** med `lightterm --toggle` (för en tangent eller en
  rullgardinsterminal).
- **Kopiera och klistra in** med tangentbord, kontextmeny och mittklick.
- **Zoom** och helskärm.
- **Utseende som GNOME-terminalen**: enhetlig mörk sidhuvudrad i samma färg som
  terminalen, centrerad titel, ikoner för ny flik, sökning och meny samt runda
  knappar för minimera, maximera och stäng.
- **Sju färgteman**: Mörk (Catppuccin), Ljus, Nord, Dracula, Solarized mörk,
  Solarized ljus och Gruvbox mörk.
- **Inställningar** för tema, teckensnitt, markör, scrollback, skal och beteende.
- **Flera fönster** i samma process.
- **Kommandoradsflaggor** och en huvudmeny med alla kommandon.
- **Tangentkommandon** med översikt (F1).
- **Terminalfunktioner**: UTF-8, 256 färger och truecolor, fet och kursiv text,
  understrykning, alternativ skärm, scrollregioner, bracketed paste,
  mushändelser (1000/1002/1003/1006) och fönstertitel via OSC.

## Beroenden

| Distribution | Paket för att bygga |
| --- | --- |
| Debian / Ubuntu | `sudo apt install build-essential pkg-config libx11-dev libxft-dev zlib1g-dev` |
| Fedora | `sudo dnf install gcc make pkgconf-pkg-config libX11-devel libXft-devel zlib-devel` |
| Arch Linux | `sudo pacman -S base-devel pkgconf libx11 libxft zlib` |

Vid körning behövs X11-biblioteken och zlib (`libx11-6`, `libxft2` och `zlib1g` på Debian/Ubuntu).
Xft drar själv in Fontconfig, FreeType och Xrender.

## Bygge och installation

```sh
make                  # bygger build/lightterm
make deb              # bygger dist/lightterm_1.1.0-1_amd64.deb (din arkitektur)
sudo make install     # installerar i /usr/local
sudo make install PREFIX=/usr   # eller direkt i /usr
make uninstall        # tar bort det som installerades
make clean            # rensar build/ och dist/
make run              # bygger och startar
```

`make install` installerar:

- `$(PREFIX)/bin/lightterm`
- `$(PREFIX)/share/applications/se.lightterm.LightTerm.desktop`
- `$(PREFIX)/share/icons/hicolor/scalable/apps/lightterm.svg`
- `$(PREFIX)/share/man/man1/lightterm.1`

För paketbyggen går det bra att sätta `DESTDIR`, till exempel
`make install DESTDIR=debian/lightterm PREFIX=/usr`.

## Debian-paket och releases

`make deb` bygger ett Debian-paket i `dist/`, till exempel
`lightterm_1.1.0-1_amd64.deb`. Paketet innehåller programmet, skrivbordsfil,
ikon, komprimerad man-sida, skalintegration och dokumentation. Installera det
med `sudo apt install ./dist/lightterm_1.1.0-1_amd64.deb`.

Färdiga paket publiceras under
[Releases](https://github.com/felixarvid2/Lite-terminal/releases). En release
skapas av arbetsflödet `.github/workflows/release.yml` när en ny eller ändrad
versionsfil i `docs/releases/v*.md` hamnar på `main`.

## Kommandoradsflaggor

```
lightterm [FLAGGA…] [KOMMANDO [ARG…]]

  -d, --directory=KATALOG   Starta i den här katalogen
  -e, --execute             Kör ett kommando i stället för skalet
  -t, --toggle              Visa eller dölj fönstret i en redan startad LightTerm
  -h, --help                Visa hjälp och avsluta
  -V, --version             Visa version och avsluta
```

Efter `-e` eller `--` tolkas resten av kommandoraden som ett kommando.
Exempel:

```sh
lightterm
lightterm -d ~/Projekt
lightterm -e htop
lightterm -e bash -c 'echo hej'
lightterm -- sh -c 'echo hej'
```

LightTerm kör bara en process. Om programmet redan är igång skickas
kommandoraden till den befintliga processen och ett nytt fönster öppnas där. En
ny flik, panel eller ett nytt fönster startar bara en ny terminal och ett nytt
skal – ingen ny programprocess. Kontakten sker via en Unix-socket i
`$XDG_RUNTIME_DIR` (annars `/tmp`), så ingen D-Bus behövs.

## Tangentkommandon

| Åtgärd | Kommando |
| --- | --- |
| Ny flik | `Ctrl+Skift+T` |
| Nytt fönster | `Ctrl+Skift+N` |
| Stäng panel | `Ctrl+Skift+W` |
| Stäng flik | `Ctrl+Skift+X` |
| Stäng fönster | `Ctrl+Skift+Q` |
| Byt flik | `Ctrl+Page Up` / `Ctrl+Page Down` |
| Välj flik 1–9 | `Alt+1` … `Alt+9` |
| Dela höger (sida vid sida) | `Ctrl+Skift+R` |
| Dela nedåt (ovanför/under) | `Ctrl+Skift+D` |
| Byt panel | `Ctrl+Skift+←` / `→` / `↑` / `↓` |
| Kopiera | `Ctrl+Skift+C` |
| Klistra in | `Ctrl+Skift+V` |
| Markera allt | `Ctrl+Skift+A` |
| Sök | `Ctrl+Skift+F` |
| Nästa / föregående träff | `F3` / `Skift+F3` |
| Öppna länk (snabblänkar) | `Ctrl+Skift+U` |
| Kopiera senaste kommandots utdata | `Ctrl+Skift+O` |
| Synkronisera skrivning i fliken | `Ctrl+Skift+M` |
| Föregående / nästa kommandoprompt | `Alt+Page Up` / `Alt+Page Down` |
| Rensa scrollback | `Ctrl+Skift+K` |
| Zooma in / ut | `Ctrl++` / `Ctrl+-` |
| Återställ zoom | `Ctrl+0` |
| Helskärm | `F11` |
| Inställningar | `Ctrl+,` |
| Tangentkommandon | `F1` |

I sökfältet växlar knapparna `Aa` och `.*` skiftlägeskänslighet respektive
reguljära uttryck. `Retur` går till nästa träff och `Skift+Retur` till föregående.
`Esc` stänger sökfältet. Ett högerklick i terminalen öppnar kontextmenyn.
Mittklick klistrar in den primära markeringen.

## Länkar

Webbadresser (`http://`, `https://`, `ftp://`, `www.`) och filvägar som finns
(`/sok/vag`, `~/fil`, även med `:rad` eller `:rad:kolumn` sist) blir klickbara.
Håll ned `Ctrl` och klicka på länken så öppnas den med `xdg-open`. Program som
skriver OSC 8-länkar (till exempel `ls --hyperlink`) fungerar också.

`Ctrl+Skift+U` startar snabblänkar: varje synlig länk får en bokstav. Tryck på
bokstaven så öppnas länken. `Esc` avbryter. Stäng av klickbara länkar med
`hyperlinks=false` i inställningarna.

## Skalintegration

Med skalintegration får LightTerm veta var kommandoprompten börjar och slutar.
Det ger tre saker:

- `Alt+Page Up` och `Alt+Page Down` hoppar mellan kommandopromptar.
- `Ctrl+Skift+O` kopierar utdata från det senaste avslutade kommandot.
- Nya flikar och paneler ärver skalets katalog (via OSC 7).

Program kan också visa förlopp i flikens titel med OSC 9;4. I bash och zsh
finns hjälpfunktionen `lightterm-progress 42` (0 stänger av).

Lägg till raden för ditt skal (justera sökvägen om du installerade i en annan
prefix än `/usr/local`):

```sh
# ~/.bashrc
[ -n "$LIGHTTERM" ] && . /usr/local/share/lightterm/lightterm-integration.bash

# ~/.zshrc
[[ -n "$LIGHTTERM" ]] && source /usr/local/share/lightterm/lightterm-integration.zsh

# ~/.config/fish/config.fish
test -n "$LIGHTTERM"; and source /usr/local/share/lightterm/lightterm-integration.fish
```

Utan skriptet fungerar terminalen som vanligt, men prompthopp och kopiering av
kommandots utdata är bara tillgängliga när skalet skickar OSC 133.

## Inställningar

Inställningarna ändras i programmet med `Ctrl+,` eller i filen
`~/.config/lightterm/lightterm.ini` (eller `$XDG_CONFIG_HOME/lightterm/lightterm.ini`).
Programmet skriver filen när du sparar i inställningsdialogen och när ett fönster
stängs.

```ini
[appearance]
theme=dark
font=DejaVu Sans Mono
font_size=11
cursor_shape=block
cursor_blink=true
bold_is_bright=true

[behavior]
scrollback=5000
copy_on_select=true
audible_bell=false
hyperlinks=true
scroll_on_output=false
scroll_on_keystroke=true
shell=

[window]
width=980
height=620
```

- `theme`: `dark`, `light`, `nord`, `dracula`, `solarized-dark`,
  `solarized-light` eller `gruvbox-dark`.
- `font` och `font_size`: teckensnittsfamilj och storlek.
- `cursor_shape`: `block`, `ibeam` eller `underline`.
- `scrollback`: antal rader som sparas, 0–200000. Högre värde använder mer minne.
- `copy_on_select`: kopiera automatiskt när text markeras (standard: på).
- `audible_bell`: hörbar klocka.
- `hyperlinks`: gör länkar klickbara med `Ctrl+klick` och snabblänkar.
- `scroll_on_output` och `scroll_on_keystroke`: när terminalen ska rulla.
- `shell`: kommandot som startar ett nytt skal. Tomt värde använder `$SHELL`.
- `width` och `height`: standardstorlek för nya fönster.

Felaktiga värden rättas automatiskt till närmaste giltiga värde. Filen kan
redigeras för hand.

## Låg minnesanvändning

LightTerm är byggt för att använda så lite minne som möjligt:

- En process och ett X11-fönster för alla flikar, paneler och fönster.
- Bara Xlib och Xft länkas in – inget GTK, VTE, GLib, Pango eller Cairo.
- Egen terminalemulering. Varje teckenruta lagras i 8 byte (tecken, förgrund,
  bakgrund, flaggor). Lediga rader allokeras först när de används.
- Scrollback är begränsad till 5000 rader som standard. Äldre rader släpps.
  En historikrad lagras bara med de celler som faktiskt används, inte med
  hela fönsterbredden. Korta rader krymper därför till några tiotals byte.
  När terminalen varit stilla en stund komprimeras dessutom fylliga rader
  med zlib. Kompakta rader ligger i block som lämnas tillbaka till
  operativsystemet när de blir tomma, så minnet sjunker även efter att
  scrollbacken fyllts och tömts. En full scrollback på 5000 rader kostar
  cirka 0,3 MB privat minne i stället för 4 MB.
- Feta och kursiva teckensnitt laddas först när de behövs.
- Ringbufferten för scrollbacken växer först när historiken fylls och krymper
  igen när scrollbacken rensas.
- Programmet är cirka 190 KB stort.

Ungefärliga mätningar i testmiljön (Xvfb 1024×768, DejaVu Sans Mono 11,
mörkt tema, standardfönster 980×620):

| Läge | Resident (RSS) | Varav privat anonymt | PSS |
| --- | --- | --- | --- |
| En terminal, tom | cirka 6,2 MB | 0,66 MB | 3,6 MB |
| Tre flikar | cirka 6,4 MB | 0,81 MB | – |
| En terminal med full scrollback (5000 korta rader) | cirka 6,6 MB | 0,99 MB | – |
| En terminal med full scrollback (cirka 7500 långa rader) | cirka 6,9 MB | 1,22 MB | – |
| Samma terminal efter Rensa scrollback | cirka 6,3 MB | 0,68 MB | – |

Varför RSS inte går under 2 MB: större delen av RSS är delade, skrivskyddade
bibliotek som måste läsas in i varje dynamiskt länkat X11-program. I testmiljön
använde ett tomt program med bara Xlib cirka 2,6 MB RSS, och med Xlib + Xft
(teckensnitt, Fontconfig, FreeType) cirka 4,8 MB innan någon terminalkod alls
har körts. LightTerms kod och data (privat anonymt minne) ligger på cirka
0,66 MB tomt och cirka 1,22 MB med full scrollback på 5000 rader. Med
`scrollback=1500` i inställningarna stannar även en helt fylld historik under
2 MB privat minne.

Minnet beror på distribution, teckensnitt och hur mycket scrollback som används.
Varje skal (till exempel bash) är en egen process och räknas inte in ovan.

## Kända begränsningar

- Text radbryts inte om när fönstret storleksändras eller zoomas. Raderna
  behåller sina kolumner; innehållet kan därför klippas vid högerkanten tills
  du ändrar storlek igen.
- Teckensnittet (DejaVu Sans Mono) saknar vissa glyfer, till exempel emoji.
  Saknade glyfer ritas inte ut och det finns ingen automatisk reservfont.
- Programmet är utvecklat och testat under Xvfb (X11 utan fönsterhanterare),
  inte på en riktig X11- eller Wayland-desktop med fönsterhanterare. Därför är
  till exempel inmatningsmetoder (IME) och urklipp mot andra program bara
  delvis provade.
- Flikar och panelers layout sparas inte mellan omstarter.
- Flikar kan inte ordnas om genom att dra dem.
- Gränssnitt, dokumentation och man-sida är på svenska.

## Idéer från andra terminaler

LightTerm har lånat de mest användbara idéerna från de största terminalprojekten
på GitHub (de 15 mest stjärnmärkta terminalerna för Linux):

| Funktion i LightTerm | Terminaler som inspirerat |
| --- | --- |
| Snabblänkar och `Ctrl+klick` | Alacritty, kitty, Rio |
| OSC 8-hyperlänkar | Ghostty, WezTerm, kitty |
| Skalintegration, prompthopp och kopiera kommandots utdata | Ghostty, kitty, WezTerm, Contour, Warp |
| Synkroniserad skrivning i delade paneler | Tilix, Terminator |
| Flikindikator för ny utdata och klocka | GNOME Terminal, Konsole, Tabby |
| Förlopp i flikens titel (OSC 9;4) | Ghostty, kitty, Tabby |
| Visa eller dölj fönstret (`--toggle`) | Guake, Tabby, Ghostty |
| Flikar, delade paneler, sökning med reguljära uttryck, teman, zoom och helskärm | fanns redan |

Saker som inte passar en lättviktig terminal på Xlib (GPU-rendering, ligaturer,
bilder i terminalen, inbyggd SSH-klient och blockbaserat gränssnitt) är inte
med.

## Licens

MIT. Se [LICENSE](LICENSE).
