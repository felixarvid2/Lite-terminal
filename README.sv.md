# LightTerm

En lättviktig terminal för Linux med flikar, delade paneler, sökning, teman och
inställningar. Terminalemuleringen är egen kod som bara använder Xlib och Xft –
inget GTK, inget VTE, inget skriptspråk. LightTerm kör som en enda process för
att hålla minnesanvändningen låg.

Det finns också en separat Wayland-version, `lightterm-wayland`, med samma
terminalkärna och funktioner. Den byggs med `make wayland` och använder
Wayland, xkbcommon, Cairo och Pango i stället för Xlib och Xft. Se
[Wayland-versionen](#wayland-versionen) nedan.

![Skärmbild av LightTerm](docs/skarmbild.png)

English documentation: [README.md](README.md).

## Funktioner

- **Flikar** med stängningsknapp, ny flik och byte av flik.
- **Delade paneler** sida vid sida eller ovanför/under, med fokusnavigering.
- **Scrollback** med begränsad historik (5000 rader som standard) som komprimeras
  när terminalen är stilla.
- **Sökning** med nästa/föregående träff, skiftlägeskänslighet och reguljära
  uttryck.
- **Klickbara länkar**: `Ctrl+klick` öppnar en webbadress eller filväg. OSC
  8-länkar stöds. `Ctrl+Skift+U` visar snabblänkar – tryck på bokstaven vid
  länken för att öppna den.
- **Skalintegration** (OSC 7, OSC 133 och OSC 9;4): hoppa mellan
  kommandopromptar med `Alt+Page Up` / `Alt+Page Down`, kopiera senaste
  kommandots utdata med `Ctrl+Skift+O`, ärv katalogen för nya flikar och visa
  förlopp i flikens titel.
- **Synkroniserad skrivning** i delade paneler (`Ctrl+Skift+M`).
- **Flikstatus**: en punkt på flikar som fått ny utdata och en klocka i
  bakgrunden.
- **Visa eller dölj fönstret** med `lightterm --toggle` (X11-versionen).
- **Säker kopiering och inklistring**: inklistring med flera rader frågar först,
  och kontrolltecken tas bort. Urklippsskrivningar från program via OSC 52
  nekas om du inte sätter `allow_osc52=true`.
- **Sessionsåterställning**: fönsterstorlek, flikar, panelindelning och
  arbetskataloger återställs vid nästa start. Stäng av med
  `restore_session=false` eller `--no-restore`.
- **Zoom** och helskärm.
- **Utseende som GNOME-terminalen**: enhetlig mörk sidhuvudrad i terminalens
  bakgrundsfärg, centrerad titel, ikoner för ny flik, sökning och meny samt
  runda knappar för minimera, maximera och stäng.
- **Tolv populära färgteman**: Catppuccin Mocha, Catppuccin Latte, Nord,
  Dracula, Solarized mörk, Solarized ljus, Gruvbox mörk, Tokyo Night,
  One Dark, Rosé Pine, Kanagawa och Monokai.
- **Inställningar** för tema, teckensnitt, markörform, språk, scrollback, skal
  och beteende.
- **Flera fönster** i samma process.
- **Kommandoradsflaggor** och en huvudmeny med alla kommandon.
- **Tangentkommandon** med översikt (F1).
- **Terminalfunktioner**: UTF-8 och truecolor, fet och kursiv text,
  understrykning och genomstrykning, alternativ skärm, scrollregioner, bracketed
  paste, mushändelser (1000/1002/1003/1006), fokusrapportering (1004), DEC
  specialgrafik (`ESC ( 0`), REP (`CSI b`), markörform DECSCUSR (`CSI Ps SP q`),
  lägesfrågor DECRQM (`CSI ? Ps $ p`), färgfrågor (OSC 10/11), fönstertitel via
  OSC samt reservteckensnitt för glyfer som basteckensnittet saknar (till
  exempel emoji och symboler från skalbara teckensnitt).
- **Gränssnitt på engelska och svenska**: engelska som standard, svenska när
  språkinställningen börjar med `sv` eller `language=sv` är satt.

## Beroenden

| Distribution | Paket för att bygga |
| --- | --- |
| Debian / Ubuntu | `sudo apt install build-essential pkg-config libx11-dev libxft-dev libfontconfig1-dev zlib1g-dev` |
| Fedora | `sudo dnf install gcc make pkgconf-pkg-config libX11-devel libXft-devel fontconfig-devel zlib-devel` |
| Arch Linux | `sudo pacman -S base-devel pkgconf libx11 libxft fontconfig zlib` |

Vid körning behövs X11-biblioteken, Fontconfig och zlib (`libx11-6`, `libxft2`,
`libfontconfig1` och `zlib1g` på Debian/Ubuntu). Xft drar själv in FreeType och
Xrender.

## Bygge och installation

```sh
make                  # bygger build/lightterm
make deb              # bygger dist/lightterm_1.2.0-1_amd64.deb (din arkitektur)
sudo make install     # installerar i /usr/local
sudo make install PREFIX=/usr   # eller direkt i /usr
make uninstall        # tar bort det som installerades
make clean            # rensar build/ och dist/
make run              # bygger och startar
```

`make install` installerar programmet, skrivbordsfilen, ikonen, man-sidan och
skalintegrationen för bash, zsh och fish under `$(PREFIX)`. Den installerar
bara X11-versionen och behöver inga Wayland-utvecklingspaket. Wayland-versionen
installeras för sig med `make install-wayland` (se nedan).

## Wayland-versionen

```sh
make wayland               # bygger build/lightterm-wayland
make wl-harness            # bygger testkompositorn build/wl_harness
make smoke-wayland         # röktester för Wayland-binären
sudo make install-wayland  # installerar binär, skrivbordsfil, ikon och man-sida
```

Paket för att bygga Wayland-versionen:

| Distribution | Paket för att bygga |
| --- | --- |
| Debian / Ubuntu | `sudo apt install build-essential pkg-config libwayland-dev wayland-protocols libxkbcommon-dev libcairo2-dev libpango1.0-dev libfontconfig1-dev libx11-dev zlib1g-dev` |
| Fedora | `sudo dnf install gcc make pkgconf-pkg-config wayland-devel wayland-protocols-devel libxkbcommon-devel cairo-devel pango-devel fontconfig-devel libX11-devel zlib-devel` |
| Arch Linux | `sudo pacman -S base-devel pkgconf wayland wayland-protocols libxkbcommon cairo pango fontconfig libx11 zlib` |

Vid körning behövs Wayland-klientbiblioteket, xkbcommon, Cairo och Pango
(`libwayland-client0`, `libxkbcommon0`, `libcairo2`, `libpangocairo-1.0-0` på
Debian/Ubuntu). Protokollkoden genereras vid bygget med `wayland-scanner` från
det installerade `wayland-protocols`.

Wayland-binären använder samma terminalkärna, inställningsfil och sessionsfil
som X11-versionen: flikar, delade paneler, sökning, teman,
inställningsdialog, sessionsåterställning, skalintegration, snabblänkar och
alla tangentkommandon. Ritningen sker med Cairo och Pango på mjukvarubuffertar
från `wl_shm`. Tangentbordet går via `wl_keyboard` med xkbcommon-keymaps och
upprepning från `wl_seat`; pekaren via `wl_pointer`.
`make install-wayland` installerar `$(PREFIX)/bin/lightterm-wayland`,
`$(PREFIX)/share/applications/se.lightterm.LightTerm.wayland.desktop`,
ikonen och `$(PREFIX)/share/man/man1/lightterm-wayland.1`.

Skillnader och begränsningar i Wayland-versionen:

- `-t` / `--toggle` kan inte dölja eller visa fönstret, eftersom Wayland saknar
  ett portabelt protokoll för det. Flaggan accepteras men ignoreras i övrigt;
  ett vanligt fönster öppnas i den körande instansen. Hjälptexten tar inte upp
  den.
- Bara det vanliga urklippet (`CLIPBOARD` via `wl_data_device`) är implementerat.
  Primärt urval saknas; mittenklick klistrar in det vanliga urklippet.
- Inget stöd för inmatningsmetoder (IME) och ingen HiDPI- eller fraktionsskalning:
  buffertarna ritas i skala 1 och kompositorn kan sträcka dem.
- Klientsidig dekor begärs med `xdg-decoration-unstable-v1` när kompositorn
  erbjuder det; annars bestämmer kompositorn.
- En instans per Wayland-skärm, via Unix-socketen
  `$XDG_RUNTIME_DIR/lightterm-wayland-<skärm>.sock`. Ingen D-Bus eller portal.
- Wayland-versionen är testad med en falsk kompositor (`make smoke-wayland`)
  och headless Weston, ännu inte på en fullständig skrivbordskompositor. Prova
  den på ditt skrivbord innan du använder den till vardags.

## Tester, sanitizers, fuzzning och mätningar

```sh
make test             # enhetstester för terminalkärna, inställningar och i18n
make asan             # bygger build/lightterm-asan med ASan + LSan + UBSan
make smoke            # röktest under Xvfb: fönster, tangenter, session, LSan
make smoke-wayland    # röktest för Wayland med falsk kompositor (ingen skärm)
make fuzz             # fuzzar tolkaren av kontrollsekvenser med sanitizers
make fuzz FUZZ_ITERS=20000
make security         # säkerhetstester med sanitizers + fuzzning (flera frön)
make security-wayland # Wayland-säkerhetstester: OSC 52, länkar, sessionsfil
make bench            # minnes- och tidsmätningar under Xvfb
```

`make security` kör fientliga tester med ASan, LSan och UBSan för OSC 8-länkar
som spammas, för stora och trasiga OSC 52-förfrågningar, sanering av
inklistrad text, tolkgränser och skadliga inställningsfiler, och fuzzar sedan
tolkaren med flera frön. `make security-wayland` kontrollerar att OSC 52 är
avstängt som standard, att länkar når `xdg-open` som ett enda argument utan
skal och att en djupt nästlad sessionsfil inte kan krascha appen.

Röktestet startar en egen Xvfb på display `:77` och hoppar över kontrollerna
om `Xvfb` eller `xdotool` saknas. `make smoke-wayland` behöver ingen skärm: det
startar en liten inbyggd kompositor (`tests/wl_harness.c`) och kontrollerar
skrivning, delning, flikar, sökning, överlägg, menyer, urklipp i båda riktningar,
inklistringsdialog, omskalning, markörkopiering, dragning av delningslinjen och
nya fönster. GitHub Actions kör samma steg vid varje push och pull request
(`.github/workflows/ci.yml`).

## Debian-paket och releases

`make deb` bygger ett Debian-paket i `dist/`, till exempel
`lightterm_1.2.0-1_amd64.deb`. Paketet innehåller båda programmen (`lightterm`
och `lightterm-wayland`), deras skrivbordsfiler, ikonen, komprimerade
man-sidor, skalintegrationen och dokumentationen. Installera det med
`sudo apt install ./dist/lightterm_1.2.0-1_amd64.deb`. Färdiga paket publiceras
under [Releases](https://github.com/felixarvid2/Lite-terminal/releases).

## Kommandoradsflaggor

```
lightterm [FLAGGA…] [KOMMANDO [ARG…]]

  -d, --directory=KATALOG   Starta i den här katalogen
  -e, --execute             Kör ett kommando i stället för skalet
  -t, --toggle              Visa eller dölj fönstret i en redan startad LightTerm
      --no-restore          Återställ inte föregående session
  -h, --help                Visa hjälp och avsluta
  -V, --version             Visa version och avsluta
```

`lightterm-wayland` accepterar samma flaggor utom `-t` / `--toggle`; kör
`lightterm-wayland --help` för dess hjälptext.

Efter `-e` eller `--` tolkas resten av kommandoraden som ett kommando.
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

När du klistrar in text med radbrytningar öppnas en bekräftelsedialog: `Retur`
klistrar in och `Esc` avbryter. Det skyddar skalprompten från att råka köra
inklistrade kommandon.

## Länkar och OSC 52

Webbadresser och filvägar som finns blir klickbara med `Ctrl+klick` (öppnas med
`xdg-open`). `Ctrl+Skift+U` startar snabblänkar. Program kan skriva till
urklippet med OSC 52, men LightTerm nekar det som standard. Slå på med
`allow_osc52=true` i inställningarna eller reglaget `Tillåt OSC 52 (urklipp)`.
En förfrågan kan innehålla cirka 6 kB avkodad text.

## Skalintegration

Med skalintegration får LightTerm veta var kommandoprompten börjar och slutar.
Det ger prompthopp (`Alt+Page Up` / `Alt+Page Down`), kopiering av senaste
kommandots utdata (`Ctrl+Skift+O`) och att nya flikar ärver katalogen (OSC 7).
Lägg till raden för ditt skal (justera sökvägen vid annan prefix än
`/usr/local`):

```sh
# ~/.bashrc
[ -n "$LIGHTTERM" ] && . /usr/local/share/lightterm/lightterm-integration.bash

# ~/.zshrc
[[ -n "$LIGHTTERM" ]] && source /usr/local/share/lightterm/lightterm-integration.zsh

# ~/.config/fish/config.fish
test -n "$LIGHTTERM"; and source /usr/local/share/lightterm/lightterm-integration.fish
```

## Sessionsåterställning

När sista fönstret stängs sparar LightTerm fönsterstorlek, flikar,
panelindelning (riktning och andel), aktiv panel och varje panels arbetskatalog i
`$XDG_CONFIG_HOME/lightterm/session` (`~/.config/lightterm/session` som
standard). Vid nästa start utan kommando byggs layouten upp igen och varje panel
startar ditt standardskal i sin sparade katalog. Stängs alla fönster tas
sessionfilen bort. Använd `--no-restore`, `-e`, `-d` eller
`restore_session=false` för att hoppa över återställningen. Pågående program
återställs inte, bara layout och kataloger.

## Inställningar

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
allow_osc52=false
restore_session=true
language=auto

[window]
width=980
height=620
```

- `theme`: `dark` (Catppuccin Mocha), `light` (Catppuccin Latte), `nord`,
  `dracula`, `solarized-dark`, `solarized-light`, `gruvbox-dark`,
  `tokyo-night`, `one-dark`, `rose-pine`, `kanagawa`, `monokai`,
  `everforest-dark`, `ayu-mirage`, `palenight`, `cobalt2`, `zenburn`,
  `nightfox` eller `github-dark`.
- `cursor_shape`: `block`, `ibeam` eller `underline`. Program kan ändra formen
  med DECSCUSR.
- `scrollback`: antal rader som sparas, 0–200000.
- `shell`: kommandot som startar ett nytt skal. Tomt värde använder `$SHELL`.
- `allow_osc52`: tillåt program att sätta urklipp via OSC 52 (standard: av).
- `restore_session`: återställ flikar, paneler och kataloger vid start
  (standard: på).
- `language`: `auto`, `en` eller `sv`. `auto` väljer svenska när `LC_ALL`,
  `LC_MESSAGES` eller `LANG` börjar med `sv`, annars engelska.
- `width` och `height`: standardstorlek för nya fönster.

Felaktiga värden rättas automatiskt till närmaste giltiga värde. Filen kan
redigeras för hand och skrivs när du sparar i inställningsdialogen och när ett
fönster stängs.

## Låg minnesanvändning

- En process och ett X11-fönster för alla flikar, paneler och fönster.
- Bara Xlib, Xft, Fontconfig och zlib länkas in – inget GTK, VTE, GLib, Pango
  eller Cairo.
- Egen terminalemulering. Varje teckenruta lagras i 8 byte. Lediga rader
  allokeras först när de används. Scrollback är begränsad till 5000 rader som
  standard, lagrar bara använda celler och komprimeras med zlib när terminalen
  är stilla.
- Feta och kursiva teckensnitt laddas först när de behövs; reservteckensnitt
  cachas (högst 32) och släpps när teckensnitt laddas om eller fönstret stängs.
- Den strippade binären är cirka 210 KB.

Mätningar 2026-12-28 (`make bench`, Xvfb 1280×800, DejaVu Sans Mono 11, mörkt
tema, standardfönster 980×620; siffrorna inkluderar skalprocessen):

| Fall | Högsta RSS | PSS | Tid |
| --- | --- | --- | --- |
| Start + tom terminal (`sh -c 'sleep 1'`) | 6,2 MB | – | 1,0 s |
| 1000 rader med färger | 6,6 MB | – | 1,1 s |
| 5000 rader (full scrollback) | 8,1 MB | – | 1,1 s |
| 100 000 rader (högsta RSS) | 8,7 MB | – | 1,6 s |
| 4 flikar efter att 3 öppnats | 6,7 MB | 4,4 MB | – |
| 1 flik före | 6,4 MB | 4,1 MB | – |

Tiderna inkluderar `sleep 1` i varje testkommando. Större delen av RSS är
delade, skrivskyddade bibliotek som läses in i varje dynamiskt länkat
X11-program. Varje extra flik kostar cirka 100 kB RSS. Varje skal (till exempel
bash) är en egen process och räknas inte in.

## Kända begränsningar

- Text radbryts inte om när fönstret storleksändras eller zoomas. Raderna
  behåller sina kolumner; innehållet kan därför klippas vid högerkanten tills
  du ändrar storlek igen.
- Reservteckensnitt täcker skalbara teckensnitt med saknade glyfer (monokrom
  Noto Emoji, Symbola, DejaVu Sans med flera). Färgade bitmaps-emoji används
  inte av Xft. Emoji med VS16 visas med bastecknet.
- X11-programmet är utvecklat och testat under Xvfb (X11 utan
  fönsterhanterare), inte på en riktig X11-desktop med fönsterhanterare.
  Wayland-versionen är testad med en falsk kompositor och headless Weston.
  Därför är till exempel inmatningsmetoder (IME) och urklipp mot andra program
  bara delvis provade i båda versionerna.
- Sessionsåterställning bygger upp flikar, paneler och kataloger, inte körande
  program.
- Flikar kan inte ordnas om genom att dra dem.
- OSC 52-urklipp är begränsat till cirka 6 kB per förfrågan.

## Licens

MIT. Se [LICENSE](LICENSE).
