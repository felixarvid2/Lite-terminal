# LightTerm

En lättviktig terminal för Linux med flikar, delade paneler, sökning, teman och
inställningar. Terminalemuleringen är egen kod som bara använder Xlib och Xft –
inget GTK, inget VTE, inget skriptspråk. LightTerm kör som en enda process för
att hålla minnesanvändningen låg.

`lightterm` är en ingång med två bakändar: X11 (Xlib och Xft) och Wayland
(Wayland, xkbcommon, Cairo och Pango). Den väljer Wayland när
`WAYLAND_DISPLAY` är satt och X11 annars. Se
[Wayland-versionen](#wayland-versionen) nedan.

![Skärmbild av LightTerm](docs/skarmbild.png)

English documentation: [README.md](README.md).

## Funktioner

- **Flikar** med stängningsknapp, ny flik, byte av flik och dragning för att
  ändra ordning.
- **Delade paneler** sida vid sida eller ovanför/under, med fokusnavigering.
- **Ombrytning**: texten radbryts igen när fönstret storleksändras eller
  zoomas, och markering och sökning följer med texten.
- **Blockmarkering**: håll `Alt` och dra för att markera en rektangel. Kopian
  tar de markerade kolumnerna från varje rad och fyller ut kortare rader med
  blanksteg.
- **Scrollback** med begränsad historik (5000 rader som standard) som komprimeras
  när terminalen är stilla.
- **Sökning** med nästa/föregående träff, skiftlägeskänslighet och reguljära
  uttryck. Sökfältet visar träffen och antalet, till exempel `3 av 17`, och
  `Esc` återställer rullpositionen från före sökningen.
- **Klickbara länkar**: `Ctrl+klick` öppnar en webbadress eller filväg. OSC
  8-länkar stöds. `Ctrl+Skift+U` visar snabblänkar – tryck på bokstaven vid
  länken för att öppna den. En fillänk med `:rad` eller `:rad:kolumn` öppnas i
  `$VISUAL`, `$EDITOR` eller inställningen `editor=` (`+rad` och `+kolumn` som
  egna argument); andra länkar öppnas med `xdg-open`.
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
- **Nitton färgteman**: Catppuccin, Nord, Dracula, Solarized, Gruvbox, Tokyo
  Night, One Dark, Rosé Pine, Kanagawa, Monokai, Everforest, Ayu Mirage,
  Palenight, Cobalt2, Zenburn, Nightfox och GitHub Dark.
- **Inställningar** för tema, teckensnitt, markörform, språk, scrollback, skal
  och beteende.
- **Flera fönster** i samma process.
- **Kommandoradsflaggor** och en huvudmeny med alla kommandon.
- **Tangentkommandon** med översikt (F1).
- **Terminalfunktioner**: UTF-8 och truecolor, fet och kursiv text,
  understrykning och genomstrykning, alternativ skärm, scrollregioner, bracketed
  paste, mushändelser (1000/1002/1003/1006), fokusrapportering (1004),
  synkroniserad utdata (DEC 2026), DEC specialgrafik (`ESC ( 0`), REP (`CSI b`),
  markörform DECSCUSR (`CSI Ps SP q`),
  lägesfrågor DECRQM (`CSI ? Ps $ p`), färgfrågor (OSC 10/11), fönstertitel via
  OSC, kitty-tangentbordsprotokollet och xterm `modifyOtherKeys` (med vanliga
  tangenter som reserv när ett program inte ber om dem), reservteckensnitt för
  glyfer som basteckensnittet saknar samt inbyggda färgbilder för tio vanliga
  emoji när inget teckensnitt har tecknet.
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
make                  # bygger build/lightterm och build/lightterm-x11
make wayland          # bygger Wayland-bakänden build/lightterm-wayland
make deb              # bygger dist/lightterm_2.0.0-1_amd64.deb (din arkitektur)
sudo make install     # installerar i /usr/local
sudo make install PREFIX=/usr   # eller direkt i /usr
make uninstall        # tar bort det som installerades
make clean            # rensar build/ och dist/
make run              # bygger och startar
```

`make install` installerar startprogrammet, X11-bakänden, aliaset
`lightterm-wayland`, skrivbordsfilen, ikonen, man-sidan och skalintegrationen
för bash, zsh och fish under `$(PREFIX)`. Den behöver inga
Wayland-utvecklingspaket. Wayland-bakänden installeras för sig med
`make install-wayland` (se nedan).

## Wayland-versionen

```sh
make wayland               # bygger Wayland-bakänden build/lightterm-wayland
make wl-harness            # bygger testkompositorn build/wl_harness
make smoke-wayland         # röktester för Wayland-bakänden
sudo make install-wayland  # installerar bakände, alias, skrivbordsfil, ikon och man-sida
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
upprepning från `wl_seat`; pekaren via `wl_pointer`. Wayland-binären stöder
också inmatningsmetoder (`text-input-v3`), HiDPI och fraktionsskalning
(`wp_viewporter` och `wp_fractional_scale_v1`), primärval
(`wp_primary_selection_unstable_v1`) och att släppa filer på fönstret
(`text/uri-list`), precis som X11-binären. En beständig bakbuffert och
skadeområden gör att bara det ändrade området ritas om (till exempel
markörcellen när markören blinkar); rullning, storleksändring, flikbyte och
temabyte ritar om hela fönstret.
`make install-wayland` installerar bakänden som
`$(PREFIX)/bin/lightterm-backend-wayland`, startaliaset
`$(PREFIX)/bin/lightterm-wayland`,
`$(PREFIX)/share/applications/se.lightterm.LightTerm.wayland.desktop`,
ikonen och `$(PREFIX)/share/man/man1/lightterm-wayland.1`.

Skillnader och begränsningar i Wayland-versionen:

- `-t` / `--toggle` kan inte dölja eller visa fönstret, eftersom Wayland saknar
  ett portabelt protokoll för det. Flaggan accepteras men ignoreras i övrigt;
  ett vanligt fönster öppnas i den körande instansen. Hjälptexten tar inte upp
  den.
- Inmatningsmetoder, fraktionsskalning, primärval och filsläpp beror på att
  kompositorn erbjuder rätt protokoll. Utan `wp_viewporter` ritas fönstret i
  skala 1; utan `text-input-v3` fungerar skrivning ändå via `wl_keyboard`.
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
make bench            # minne, tid, ledig CPU och tangent-till-skärm (X11 + Wayland)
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
inklistringsdialog, omskalning, markörkopiering, primärval, dragning av
delningslinjen, flikdragning, nya fönster, inmatningsmetoder,
fraktionsskalning, filsläpp, skadeområden och de inbyggda emoji-bilderna.
GitHub Actions kör samma steg vid varje push och pull request
(`.github/workflows/ci.yml`).

## Debian-paket och releases

`make deb` bygger ett Debian-paket i `dist/`, till exempel
`lightterm_2.0.0-1_amd64.deb`. Paketet innehåller startprogrammet, båda
bakändarna (`lightterm-x11` och `lightterm-backend-wayland`), aliaset
`lightterm-wayland`, deras skrivbordsfiler, ikonen, komprimerade man-sidor,
skalintegrationen och dokumentationen. Installera det med
`sudo apt install ./dist/lightterm_2.0.0-1_amd64.deb`. Färdiga paket publiceras
under [Releases](https://github.com/felixarvid2/Lite-terminal/releases).
Planerade utgåvor fram till 3.0.0 finns i [docs/roadmap.md](docs/roadmap.md).

## Kommandoradsflaggor

```
lightterm [FLAGGA…] [KOMMANDO [ARG…]]

  -d, --directory=KATALOG   Starta i den här katalogen
  -e, --execute             Kör ett kommando i stället för skalet
  -t, --toggle              Visa eller dölj fönstret i en redan startad LightTerm
      --no-restore          Återställ inte föregående session
      --migrate-config      Visa hur konfigurationen skulle migreras (torrkörning)
      --backend=x11|wayland Tvinga en bakände i stället för att välja från WAYLAND_DISPLAY
  -h, --help                Visa hjälp och avsluta
  -V, --version             Visa version och avsluta
```

`lightterm-wayland` accepterar samma flaggor utom `-t` / `--toggle`; kör
`lightterm-wayland --help` för dess hjälptext. `--backend` hanteras av
startprogrammet; bakänden accepterar samma flaggor. Flaggor efter `-e` eller
`--` skickas till kommandot.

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
En förfrågan får strömma in över flera läsningar och innehålla upp till
`osc52_max` byte avkodad text (standard 65536, intervall 1024–16777216).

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
startar ditt standardskal i sin sparade katalog. Stängs sista fönstret utan
beständiga sessioner tas sessionfilen bort; sessionsfönster behåller sitt
tillstånd i servern i stället. Använd `--no-restore`, `-e`, `-d` eller
`restore_session=false` för att hoppa över återställningen. Pågående program
återställs inte, bara layout och kataloger.

## Inställningar

```ini
version=2

[appearance]
theme=dark
font_family=DejaVu Sans Mono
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
persistent_sessions=true
detach_on_close=true
notifications=false
visual_bell=false
language=auto

[window]
window_width=980
window_height=620

[keys]
# egna tangentbindningar (reserverat för 2.2)

[themes]
# egna teman (reserverat för 2.2)
```

- `theme`: `dark` (Catppuccin Mocha), `light` (Catppuccin Latte), `nord`,
  `dracula`, `solarized-dark`, `solarized-light`, `gruvbox-dark`,
  `tokyo-night`, `one-dark`, `rose-pine`, `kanagawa`, `monokai`,
  `everforest-dark`, `ayu-mirage`, `palenight`, `cobalt2`, `zenburn`,
  `nightfox` eller `github-dark`.
- `font_family` och `font_size`: teckensnittsfamilj och storlek. Den gamla
  nyckeln `font` fungerar fortfarande men skriver en varning.
- `cursor_shape`: `block`, `ibeam` eller `underline`. Program kan ändra formen
  med DECSCUSR.
- `scrollback`: antal rader som sparas, 0–200000.
- `shell`: kommandot som startar ett nytt skal. Tomt värde använder `$SHELL`.
- `editor`: kommando för fillänkar med radnummer, används när `$VISUAL` och
  `$EDITOR` saknas (standard: tomt).
- `allow_osc52`: tillåt program att sätta urklipp via OSC 52 (standard: av).
- `osc52_max`: största OSC 52-skrivning i byte avkodad text (standard: 65536,
  intervall 1024–16777216).
- `restore_session`: återställ flikar, paneler och kataloger vid start
  (standard: på).
- `persistent_sessions`: använder sessionsservern automatiskt (standard: på).
- `detach_on_close`: att stänga ett fönster behåller sessionen (standard: på).
- `notifications`: skicka OSC 9- och OSC 777-aviseringar till skrivbordet när
  fönstret inte har fokus (standard: av). Använder `notify-send` eller `gdbus`.
- `visual_bell`: blinka i sidhuvudet vid BEL i stället för ljud (standard: av).
- `language`: `auto`, `en` eller `sv`. `auto` väljer svenska när `LC_ALL`,
  `LC_MESSAGES` eller `LANG` börjar med `sv`, annars engelska.
- `window_width` och `window_height`: standardstorlek för nya fönster. De gamla
  nycklarna `width` och `height` fungerar fortfarande men skriver en varning.

Felaktiga värden kläms eller ersätts med standardvärdet. I en version 2-fil
skriver programmet en varning med radnummer. Gamla version 1-filer migreras vid
start: originalet sparas som `lightterm.ini.v1.bak`, och
`lightterm --migrate-config` visar rapporten utan att ändra någon fil. Filen kan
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
- Inline-bilder (Sixel och Kitty-grafik) är begränsade: 16 MiB per bild,
  64 MiB totalt, och den äldsta bilden kastas först.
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

Den 2026-12-29 mätte det utökade skriptet också Wayland-binären med den falska
kompositören (fönster 900×600): 1,6 MB högsta RSS för en start med 1000 färgade
rader och 0 % ledig CPU under 2 s (bara den blinkande markören ritas om).
Mätningen av tangent-till-skärm behöver `xdotool` och `xwd`; de fanns inte i
testmiljön, så den siffran återstår.

## Kända begränsningar

- Reservteckensnitt täcker skalbara teckensnitt med saknade glyfer (monokrom
  Noto Emoji, Symbola, DejaVu Sans med flera). Färgade bitmaps-emoji används
  inte av Xft. När varken huvudteckensnittet eller ett reservteckensnitt har
  tecknet ritas tio vanliga emoji från en liten inbyggd uppsättning 16×16-bilder
  (`src/emoji.c`); andra färgemoji visas som saknad glyf. VS16 väljartecken
  ignoreras, så bastecknet används.
- X11-programmet är utvecklat och testat under Xvfb (X11 utan
  fönsterhanterare), inte på en riktig X11-desktop med fönsterhanterare.
  Wayland-versionen är testad med en falsk kompositor och headless Weston.
  Därför är till exempel inmatningsmetoder (IME) och urklipp mot andra program
  bara delvis provade i båda versionerna.
- Sessionsåterställning bygger upp flikar, paneler och kataloger, inte körande
  program.
- OSC 52-urklipp begränsas av `osc52_max` (64 kB avkodad text som standard).

## Licens

MIT. Se [LICENSE](LICENSE).

## Flikar och paneler (1.7.0)

- Rullande flikrad med mushjulet över sidhuvudet; aktiv flik syns alltid.
- Byt namn på flik: dubbelklick, meny eller Alt+Skift+N; sparas i sessionen.
- Stängningsbekräftelse när ett barnprogram körs (Retur stänger, Esc avbryter).
- Panelkontroll: Alt+Skift+piltangenter ändrar storlek, Alt+Skift+Z maximerar/återställer, Alt+Skift+E gör panelerna lika stora.

## En ingång och config v2 (2.0.0)

`lightterm` startar Wayland-bakänden när `WAYLAND_DISPLAY` är satt och X11
annars. `--backend=x11` eller `--backend=wayland` tvingar en bakände och
`lightterm-wayland` är ett alias som alltid väljer Wayland. Bakändarna
installeras som `lightterm-x11` och `lightterm-backend-wayland`.

`lightterm.ini` börjar nu med `version=2` och använder `font_family`,
`window_width` och `window_height`; gamla `font`, `width` och `height`
fungerar fortfarande men skriver en varningsrad. Gamla v1-filer migreras
automatiskt vid start: originalet sparas som `lightterm.ini.v1.bak`,
ogiltiga värden kläms eller ersätts med standardvärdet och rapporteras med
radnummer, och okända nycklar hoppas över. Kör `lightterm --migrate-config`
för en torrkörning: den skriver rapporten utan att ändra filen eller skapa
en säkerhetskopia. Sparade filer innehåller tomma `[keys]` och
`[themes]`-avsnitt.

## Din LightTerm (2.2.0)

- Egna teman ligger i `~/.config/lightterm/themes/*.ini` och visas i
  temaväljaren. Nycklar: `label`, `dark`, `fg`, `bg`, `cursor`,
  `selection_bg`, `selection_fg`, `color0`–`color15`.
- Bind om åtgärder i `[keys]`, till exempel `new_tab=ctrl+alt+t`. Bindningen
  ersätter standardtangenten för åtgärden; ogiltiga tangenter och krockar
  rapporteras med radnummer och hoppas över. Återställ standard rensar dem.
- Spara `lightterm.ini` så tillämpas ändringar på öppna fönster inom ungefär
  en halv sekund, utan omstart.
- Profiler: `lightterm --profile work` läser `lightterm.ini` och därefter
  `~/.config/lightterm/profiles/work.ini`. Sparade inställningar hamnar i
  den aktiva profilfilen.

## Utseende (2.3.0)

- `opacity=0.95` (0,3–1,0) gör terminalbakgrunden genomskinlig på ett skrivbord
  med compositing. På X11 förblir fönstret ogenomskinligt när ingen
  compositing-hanterare finns. På Wayland får bara terminalbakgrunden alfa;
  text och markör är ogenomskinliga.
- `padding=8` (0–40) styr den inre marginalen runt terminaltexten.
- Temaväljaren har ett filterfält och en förhandsvisning av bakgrund,
  förgrund, markör och alla 16 palettfärger.

## Terminalkompatibilitet (2.4.0)

- Terminfoposterna `lightterm` och `lightterm-256color` installeras under
  `share/terminfo`. Sätt `term_name` i `[behavior]` för att välja `TERM` till
  barnskalet; standarden är fortfarande `xterm-256color`.
- SGR `4:0`–`4:5` väljer ingen, rak, dubbel, vågig, streckad och luckerad
  understrykning. SGR `21` ger dubbel understrykning och `24` stänger av.
  SGR `58` och `59` sätter och återställer understrykningsfärgen.
- OSC 4 sätter eller frågar palettindex 0–15, och OSC 104 återställer en post
  eller hela paletten till temat. DECRQSS svarar på frågor om SGR,
  markörform och rullningsområde. XTGETTCAP svarar på terminfofrågor för
  `TN`, `Co`, `RGB`, `Su`, `Ss`, `Smulx` och `Setulc`.

## Skalintegration (2.5.0)

- `lightterm --install-integration [bash|zsh|fish|nu]` lägger till
  integrationsraden i skalets rc-fil efter bekräftelse och sparar en `.bak`-
  kopia. Den gör inget om raden redan finns.
  `--remove-integration` tar bort raden igen.
- Nushell-integrationen finns i `lightterm-integration.nu` tillsammans med
  skripten för bash, zsh och fish. Skripten skickar OSC 7 och OSC 133; andra
  skal kan göra samma sak.
- Utgångsstatusen från OSC 133;D skiljer en ledig prompt från ett körande
  kommando. Stängningsbekräftelse och bakgrundsnotiser använder det läget.

## Tangentbord och skalning (2.6.0)

- Tab och Skift+Tab flyttar fokus genom inställningarna med en synlig
  fokusring. Blanksteg och Retur aktiverar fokuserat reglage, piltangenter
  ändrar värden och flyttar i listor, och Esc stänger dialogen eller listan.
  F10 öppnar menyn; menyer, rullgardinslistor, sökfältet och
  inklistringsdialogen går att styra med tangentbordet.
- `ui_scale` (0,5–3,0, standard 1,0) skalar texten i sidhuvud, menyer,
  dialoger och sökfältet separat från terminalens teckenstorlek. På Wayland
  tillkommer kompositorns skalning ovanpå.

## Snabb under last (2.7.0)

- Varje varv i händelseloopen läser högst 64 KiB från en terminal (båda
  bakändarna), så tangenter, pekare och ritning hinner emellan när ett
  program skriver mycket utdata.
- Komprimeringen av scrollback är tidsdelad: när terminalen är upptagen
  komprimeras högst 16 rader per varv i stället för att vänta på ledighet.
- Prestandaskriptet har nya fall för ihållande utdata (`yes`), bildtung
  scrollback, delade paneler och sökning i full scrollback. Högsta minne,
  tid, ledig CPU och tangent-till-skärm redovisas för X11 och Wayland.

## Beständiga sessioner (3.0.0)

Beständiga sessioner är på som standard. En bakgrundsprocess per användare
äger terminalerna; att stänga fönstret kopplar loss det. Använd
`--no-session` för det gamla lokala beteendet, eller `--experimental-session`
för att tvinga sessionsstart med ett kommando.

```sh
lightterm --experimental-session   # koppla till sessionen "default"
lightterm attach jobb              # öppna ett fönster mot sessionen "jobb"
lightterm sessions                 # lista sessioner
lightterm detach jobb              # stäng fönstret, behåll skalet
lightterm kill jobb                # avsluta sessionen
```

Att stänga ett fönster kopplar loss det. Alla skal och paneler i fönstret
fortsätter i servern och nästa anslutning spelar upp utdataloggen (högst
4 MiB) för varje panel så att samma bild, flikindelning och kataloger kommer
tillbaka. Nya flikar och nya paneler får egna serversessioner (`NAMN`,
`NAMN.1`, `NAMN.2`, ...). Att stänga en flik eller panel uttryckligen
avslutar bara panelens skal; med `detach_on_close=false` avslutar
fönsterstängningen alla paneler i fönstret. Socketen ligger i
`$XDG_RUNTIME_DIR` (eller en privat katalog under `/tmp`), har rättighet
0600, kontrollerar motpartens användar-ID och tar emot begränsade
meddelanden. Sessionens namn, storlek, arbetskataloger, panelgrupper och
layout (flikar, delningar, aktiv flik och aktiv panel) sparas i
`$XDG_STATE_HOME/lightterm/sessions.state` (format 2) för återställning
efter en serveromstart. Servern avslutas när ingen klient och ingen session
finns kvar. En borttagen eller ersatt socket, eller ett oväntat avslut, gör
att servern avslutas utan att skriva tillståndsfilen, så sparade sessioner
skrivs inte över; bara en normal avslutning utan sessioner rensar den.
