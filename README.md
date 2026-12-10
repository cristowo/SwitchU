<!-- Bloque compartido: es el mismo en cristowo/SwitchU y cristowo/Switify. -->
# SwitchU + Switify (fork de cristowo)

Un menú HOME estilo Wii U para Switch, con tus juegos, carpetas, temas y música
de tres fuentes: canciones propias, **Spotify** y **YouTube Music**.

| Repositorio | Fork de | Rama | Qué es |
| --- | --- | --- | --- |
| [cristowo/SwitchU](https://github.com/cristowo/SwitchU) | [PoloNX/SwitchU](https://github.com/PoloNX/SwitchU) | `master` | El menú HOME |
| [cristowo/Switify](https://github.com/cristowo/Switify) | [DomazinUS/Switify](https://github.com/DomazinUS/Switify) | `switchu` | El servicio que trae Spotify |

![HOME con el tema Luciérnagas](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home.jpg)

## HOME

Iconos de **1x1 a 5x2**: cuadrados, horizontales y verticales, mezclados en la misma página.

| Iconos de varios tamaños | Elegir el tamaño de cada juego |
| --- | --- |
| ![Una página con iconos de varios tamaños](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home-page.jpg) | ![El selector de tamaño del icono](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/icon-size.jpg) |
| **Cuadrícula a tu medida** | **Mover páginas** |
| ![Elegir columnas y filas de la cuadrícula](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/grid-size.jpg) | ![Cambiar una página de lugar](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/page-move.jpg) |
| **Rellenar una página con una forma** | |
| ![Formas para rellenar una página](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home-layouts.jpg) | |

- Cada tamaño de cuadrícula guarda su propio orden ("Mi orden").
- Con **+** mantenido se editan las páginas: moverlas, rellenarlas, cambiar la cuadrícula.

### Carpetas

| Una carpeta con su logo y color | Sus opciones |
| --- | --- |
| ![Carpeta de Metal Slug en HOME](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home-folder.jpg) | ![Color, cuadrícula y estilo de la carpeta](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/folder-options.jpg) |

Color a elección, el logo como portada y una cuadrícula propia dentro de cada carpeta.

## Música

Tres fuentes, una sola suena a la vez. **L / R** cambia de fuente en el reproductor.

| Canciones del menú | Spotify | YouTube Music |
| --- | --- | --- |
| ![Reproductor con las canciones del menú](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/music-songs.jpg) | ![Reproductor con Spotify](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/music-spotify.jpg) | ![Reproductor con YouTube Music](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/music-youtube.jpg) |

- El disco gira con la carátula. Al cambiar de canción, unos puntos giran hasta que la nueva suena.
- Barras de espectro reales con Spotify y YouTube.
- Buscar, playlists, cola y éxitos del momento. **Y** mueve canciones en la cola.
- YouTube Music sin cuenta: busca playlists públicas, guarda las que te gusten (**Y**), renómbralas,
  y añade las tuyas pegando su enlace en `config/SwitchU/ytmusic/links.txt` de la SD.

| La cola | La música en cada lugar (Ajustes → Suspender) |
| --- | --- |
| ![La cola de Spotify en el reproductor](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/music-queue.jpg) | ![Icono, bloqueo y carátula para cada fuente](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/settings-music.jpg) |

| La canción siempre a mano | Ajustes rápidos (L) |
| --- | --- |
| ![El icono de la canción arriba a la izquierda](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home-music-tile.jpg) | ![Ajustes rápidos con la música y los botones de energía](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/quick-settings.jpg) |

El icono de arriba a la izquierda abre el reproductor. En los ajustes rápidos están
la cola, los controles y **Suspender / Reiniciar / Apagar / Hekate**.

## Pantalla de bloqueo

| Al despertar | Con música y la carátula |
| --- | --- |
| ![Pantalla de bloqueo](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/lock.jpg) | ![Pantalla de bloqueo con la carátula del álbum](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/lock-album.jpg) |

- Contraseña opcional.
- Con música: **L / R** cambia de canción y **ZR** pausa. La carátula y el disco giratorio son opcionales.
- Cada fuente se configura aparte (Ajustes → Suspensión → Música).

## Y además

| | |
| --- | --- |
| **Temas** | Cinco propios (Luciérnagas, Pantano, Lluvia, Nieve, Luciérnagas verdes), con lluvia y nieve animadas y rotación al azar o por hora. |
| **Menús del sistema** | Álbum, Mii, mandos, internet y usuarios se abren y se cierran con un fundido. |
| **Fluidez** | Las carátulas cargan en segundo plano y volver a HOME desde un juego es más rápido. |
| **Música y sueño** | La consola no se suspende sola mientras suena música. YouTube y Spotify retoman la canción al despertar. |
| **Cerrar juego** | Pide confirmación y cierra al instante. |

## Créditos

| Proyecto | Autor | Qué viene de ahí |
| --- | --- | --- |
| [SwitchU](https://github.com/PoloNX/SwitchU) | [PoloNX](https://github.com/PoloNX) y colaboradores, entre ellos [bshurikan](https://github.com/bshurikan) | El menú en sí (GPL-3.0). Inspirado en [uLaunch](https://github.com/Xortroll/uLaunch), de Xortroll. |
| [HomeNX](https://github.com/ad3333m/homenx) | [ad3333m](https://github.com/ad3333m) | Pantalla de bloqueo (de PowerCmptr) y su contraseña, zoom al salir de un juego, nombres personalizados, temperatura. |
| [CardsNX](https://github.com/ad3333m/CardsNX) | [ad3333m](https://github.com/ad3333m) | Diseño del reproductor, botones de energía con Hekate, fundido a los menús del sistema, certificados HTTPS. |
| [Switube](https://github.com/dl3g0/Switube) | [dl3g0](https://github.com/dl3g0) | El módulo de YouTube Music (GPL-3.0), en la versión adaptada por HomeNX y CardsNX. |
| [Switify](https://github.com/DomazinUS/Switify) | HiroshiYamauchi | Spotify (GPL-3.0 / GPL-2.0), sobre [cspot](https://github.com/feelfreelinux/cspot) de feelfreelinux. |
| [hekate](https://github.com/CTCaer/hekate) | [CTCaer](https://github.com/CTCaer) | El botón Hekate reinicia en su menú. |

Cambios de estos forks: cristowo, con Claude Code (Anthropic). Todo el trabajo original
pertenece a sus autores y estos forks mantienen sus licencias.

## Instalar

Necesitas una Switch con **Atmosphère**.

**1. SwitchU** (incluye YouTube Music, que no pide cuenta)

Copia en la raíz de la SD las carpetas `atmosphere`, `switch` y `config` de `sd_out`
(o de la release) y reinicia. SwitchU reemplaza el HOME (`0100000000001000`).

**2. Spotify** (opcional, necesita Spotify Premium)

1. Extrae en la raíz de la SD `Switify-0.7.0.zip` y `Switify-Overlay-0.5.0.zip`, de la
   [release de Switify](https://github.com/DomazinUS/Switify/releases/latest).
2. Abre la app **Switify** y, con el móvil en la misma Wi-Fi, elige **Switify** en
   *Conectar a un dispositivo* de Spotify. Solo se hace una vez.
3. Copia el servicio de este fork encima de
   `atmosphere/contents/4200000000535754/exefs.nsp` (ver *Compilar*). Con el oficial
   también suena, pero sin barras reales y con cortes al despertar.
4. Reinicia.

**Dentro de un juego**

| | Sigue sonando | Cambiar canción |
| --- | --- | --- |
| Spotify | Sí | Botón HOME, o el overlay **Switify** en [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) |
| YouTube Music | Sí | Botón HOME (todavía sin overlay) |

<details>
<summary><b>Detalles técnicos</b> (Switify, protocolo, compilar)</summary>

### Cambios en el servicio de Switify

El detalle está en `SWITCHU-CHANGES.md` de Switify.

- **Barras reales** (`GetAudioLevels`, comando 38): 32 bandas del audio, solo si alguien las pide.
- **Retomar tras suspender** (`ReloadCurrent`, comando 39): espera la sesión y sigue la misma canción donde iba.
- **Playlists fijadas en HOME** (comandos 40 a 43): URI e imagen de una playlist, y reproducirla por su URI.
- **Sin cortes al reconectar**: guarda unos segundos de canción por adelantado y sigue el mismo stream.
- **Más estable**: el CDN y los saltos rápidos de canción ya no lo cierran ni cambian de canción.
- **Menos memoria**: el heap crece en pasos de 2 MiB y cuenta como applet, así abrir HOME sobre un juego no agota la memoria del sistema.

Con el servicio **oficial** de Switify, Spotify también funciona, pero sin barras reales y
con saltos o silencio al despertar. El overlay y la app oficiales sirven tal cual.

### Protocolo

`phase2/common/include/switify/ipc_protocol.h` (Switify) y
`projects/menu/src/core/SwitifyProtocol.hpp` (SwitchU) deben coincidir: un comando nuevo va en los dos.

### Compilar

- **SwitchU**: xmake y devkitPro (ver "How to build" más abajo).
- **Servicio de Switify**: devkitA64 r30 (GCC 16). Desde la raíz de Switify:

  ```
  cmake -S phase2/sysmodule -B phase2/build_engine -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake -DCMAKE_BUILD_TYPE=Release
  ninja -C phase2/build_engine switify-background-package
  ```

  Copia `phase2/build_engine/switify-background.nsp` como `sdmc:/atmosphere/contents/4200000000535754/exefs.nsp`.

</details>

---

<!-- Fin del bloque compartido. Abajo sigue el README original del proyecto. -->

<div align="center">
<img alt="SwitchU" width="125px" src="https://github.com/user-attachments/assets/5d237f16-684b-46ee-a2e8-9a1c71455c5b" />

# SwitchU
### Wii U/3DS style custom home menu for Nintendo Switch

</div>

<p align="center">
  <a href="https://github.com/PoloNX/SwitchU/releases/latest"><img src="https://img.shields.io/github/v/release/PoloNX/SwitchU" alt="Latest release"></a>
  <a href="https://github.com/PoloNX/SwitchU/releases"><img src="https://img.shields.io/github/downloads/PoloNX/SwitchU/total" alt="Downloads"></a>
  <a href="https://github.com/PoloNX/SwitchU/blob/master/LICENSE"><img src="https://img.shields.io/github/license/PoloNX/SwitchU" alt="License"></a>
  <a href="https://github.com/PoloNX/SwitchU/actions"><img src="https://img.shields.io/github/actions/workflow/status/PoloNX/SwitchU/switch.yml?branch=master" alt="Build"></a><br>
  <a href="https://polonx.github.io/SwitchU-Themes/"><img src="https://img.shields.io/badge/Theme%20Studio-polonx.github.io-6364EE" alt="Theme Studio"></a>
</p>

---

SwitchU brings a fully customisable HOME experience to Nintendo Switch, with folders, widgets, artwork, portrait support, a customisable lock screen, built-in music and a community-driven Theme Shop. It runs on Atmosphère and can be turned on or off at any time with the on-console SwitchU Manager.

<p align="center">
  <a href="#screenshots">Screenshots</a> &nbsp;&middot;&nbsp;
  <a href="#-features">Features</a> &nbsp;&middot;&nbsp;
  <a href="#-before-you-install">Before you install</a> &nbsp;&middot;&nbsp;
  <a href="#-installation">Installation</a> &nbsp;&middot;&nbsp;
  <a href="#-themes--icon-workshop">Themes</a> &nbsp;&middot;&nbsp;
  <a href="#-frame-tap-optional">Frame Tap</a> &nbsp;&middot;&nbsp;
  <a href="#-known-issues">Known issues</a> &nbsp;&middot;&nbsp;
  <a href="#-how-to-build">Build</a> &nbsp;&middot;&nbsp;
  <a href="#-credits">Credits</a>
</p>

## Screenshots

<img width="1280" height="720" alt="2026110414441100-010000000000100D" src="https://github.com/user-attachments/assets/3d080713-d8f0-467d-bf0e-ba076060d512" />
<img width="1280" height="720" alt="2026110414433200-010000000000100D" src="https://github.com/user-attachments/assets/454a3adb-2b70-4cf2-82cf-af4f1969bfa8" />
<img width="1280" height="720" alt="2026110414440300-010000000000100D" src="https://github.com/user-attachments/assets/6b031e63-5299-429c-bdd2-4d129abb31d3" />

<details>
  <summary><b>More screenshots</b></summary>

Folders in grid and single-row views
<img width="1280" height="720" alt="2026110414432400-010000000000100D" src="https://github.com/user-attachments/assets/2c0dbdd5-5379-42a8-87f1-6a92efc7323b" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/d8011e29-11de-429b-95d0-daf7e945262d" />

Heroes and posters for titles
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/4292389f-a3a1-4bba-93b3-4aaf6aff0218" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/a3f6c8b6-a1a5-48cb-871c-38fb93acb14d" />

Quick Settings sidebar with built-in music player
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/1873f45f-06b9-4f15-863a-e0b300df9d51" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/b0050d53-158c-456a-82f3-b8ef5abb732b" />

Alternate tile sizes in grid view
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/1b830aca-5f70-4d21-a2fb-e64345537773" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/60530c41-a439-4c15-9f17-d8cbd9de6a0c" />

Theme Shop with community themes and icon packs
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/9368fb6e-748c-4ad8-8638-0647841f8718" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/66293182-4cf0-4189-be6c-eae0e2d348fe" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/befe9bd1-ed5b-411a-a434-dc2704a60da3" />

<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/5051b15b-5f5a-4b52-ab5d-eb4858253308" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/d5e3c14e-2b59-49a0-8adb-679cafef4dd6" />
<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/5c4c67b9-f898-40d4-96dc-504cb0500415" />

</details>

## ✨ Features

| Area | What you get |
|------|----------------|
| **Home menu** | Grid or single-row shelf, folders, 1×1 to 4×2 tiles, instant return to where you left off, touch + trigger navigation |
| **Widgets** | Clock, batteries (console + controllers), recently played, playtime, random screenshot, image / GIF pins |
| **Flip-Grip / Portrait** | Upright HOME for Flip-Grip (rotate either way) with its own grid; mirror landscape or keep a separate layout |
| **Theme Shop** | Browse, preview and install community themes, icon packs (with tint modes), sounds and music |
| **Theme Studio** | Build and submit themes / icon packs from the web <br> [![Open Theme Studio](https://img.shields.io/badge/Open_Theme_Studio-6364EE?style=for-the-badge)](https://polonx.github.io/SwitchU-Themes/) |
| **SteamGridDB** | Covers, posters, heroes and logos; hero quality + blur; per-title Customize Hero (crop / pan / zoom) |
| **Lock Screen** | Clock fonts, transitions, your own picture; optional Sign-in (PIN / password / pattern / combo) |
| **PlayGuard Support** | Stock parental play timer honoured; blocked launches ask for the parental PIN |
| **Quick Settings** | Brightness (synced with stock / Tesla), volume, Wi-Fi, Bluetooth audio, sleep and power |
| **Music** | Player with playlists, shuffle / repeat, fullscreen view, resume on return - put tracks in `sdmc:/switch/SwitchU/music/` |
| **Controllers** | Joy-Con (incl. single sideways), Pro, GameCube; Wired Communication and Change Grip/Order like stock; controller-layout button legend (R3) |
| **Display** | Live dock / undock fit; TV Resolution and Screen Size like stock |
| **Languages** | 13: English, French, German, Spanish, Italian, Dutch, Portuguese (BR), Russian, Hungarian, Japanese, Chinese (Simplified / Traditional), Korean |
| **Accessibility** | Voice Guidance (text-to-speech) with its own language; toggle with **+** and **−** together |
| **Clock sync** | Public HTTPS time when Nintendo's servers are blocked |
| **Performance** | Battery Saver and Performance Boost to trade visuals for power or smoothness |
| **Frame Tap** | Optional USB HOME capture with [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap) (see below) |
| **Manager** | Enable / disable SwitchU and update it on the console |

> [!NOTE]
> **Forgot your Lock Sign-in?** Delete `sdmc:/config/SwitchU/lock_auth.bin` on the SD card, then reopen HOME. Sign-in is a privacy lock for shared consoles, not strong security.

## ⚠️ Before you install

> [!WARNING]
> **Use emuMMC.** SwitchU is a custom HOME menu running on CFW. Like any CFW homebrew, running it on a sysNAND that connects to Nintendo's online services carries a ban risk (see [#114](https://github.com/PoloNX/SwitchU/issues/114)). Keep your sysNAND clean and use emuMMC instead.

- You need a Switch running **[Atmosphère](https://github.com/Atmosphere-NX/Atmosphere)**.
- Set the console's **date and time** correctly (or use clock sync in Settings). SteamGridDB and the Theme Shop rely on HTTPS.

## 💿 Installation

1. Download **`SwitchU.zip`** from the [latest release](https://github.com/PoloNX/SwitchU/releases/latest).
2. Extract it to the **root of your SD card**, merging the `atmosphere/` and `switch/` folders.
3. Eject the SD card safely, then **reboot** into Atmosphère.

```text
sdmc:/
├── atmosphere/
│   └── contents/0100000000001000/   ← SwitchU (replaces the HOME menu)
└── switch/
    ├── SwitchU/                      ← menu files, music/, themes/, icons/
    └── SwitchU-Manager/
        └── SwitchU-Manager.nro       ← enable / disable, updates
```

**Updating:** open **SwitchU Manager → Update**, or extract the new ZIP over the old one. Settings, themes, layouts and Sign-in are kept.

**Turning it off:** use SwitchU Manager, or rename `atmosphere/contents/0100000000001000` on the SD card and reboot to get the stock HOME menu back.

## 🎨 Themes & Icon Workshop

[![Open Theme Studio](https://img.shields.io/badge/Open_Theme_Studio-6364EE?style=for-the-badge)](https://polonx.github.io/SwitchU-Themes/)

Browse the live catalogue, edit themes with a live preview (colours, backgrounds, fonts, audio) and submit themes or icon packs with GitHub sign-in. On the Switch, open **Theme Shop** to install and apply them.

**Manual install:** unzip a theme so you have a folder with `theme.json` inside, copy it to `sdmc:/switch/SwitchU/themes/<theme-id>/`, then apply it from **Theme Shop → Installed**.

> [!NOTE]
> Theme Shop installs go to `sdmc:/config/SwitchU/themes/` (that copy wins if the same id is in both places). Icon packs install under `sdmc:/switch/SwitchU/icons/`. Catalogue repo: [PoloNX/SwitchU-Themes](https://github.com/PoloNX/SwitchU-Themes).

## 📹 Frame Tap (optional)

Stream the SwitchU HOME menu to a PC over USB with **[Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap)** (v0.7.24 or later for HOME audio and screen-off while streaming).

1. Install Frame Tap per its release notes.
2. In **Frame Tap Manager → Beta**, turn **Stream the HOME menu** on.
3. Reboot, then connect the Viewer.

SwitchU turns on **Battery Saver** automatically while the Viewer needs memory, so both fit.

<img width="1027" height="730" alt="Frame Tap viewer showing SwitchU" src="https://github.com/user-attachments/assets/701c8f9f-2143-4e2d-9d62-7f6bccde0f66" />

## 🩹 Known issues

- Some settings are not implemented yet.
- Heavy sysmodule stacks can run HOME short of memory, causing failed boots, black screens or a stopped clock. Trim your stack, or try [Born to Honk's Atmosphère fork](https://github.com/borntohonk/Atmosphere/releases/tag/1.12.1+), which can reclaim more memory on firmware 20+ and doesn't need sys-patch.
- Screenshots may lag the newest UI; see the [release notes](https://github.com/PoloNX/SwitchU/releases) for the latest visuals.

## 🤝 Contributing

Bug reports and pull requests are welcome: open an [issue](https://github.com/PoloNX/SwitchU/issues) when something breaks, or a PR with a fix or improvement. Theme and icon creators can submit through [Theme Studio](https://polonx.github.io/SwitchU-Themes/).

## 🔨 How to build

Requires [devkitPro](https://devkitpro.org/wiki/Getting_Started) and [Xmake](https://xmake.io/#/).

```bash
git clone --recursive https://github.com/PoloNX/SwitchU
cd SwitchU

# HOME menu replacement (use --homebrew=y for a test .nro instead)
xmake f -p cross --toolchain=devkita64 --homebrew=n --backend=deko3d
xmake
```

Outputs go to `build/cross/aarch64/<mode>/`. Clean with `xmake clean`.

## 👾 Credits

- [PoloNX](https://github.com/PoloNX) and everyone who ships SwitchU
- [bshurikan](https://github.com/bshurikan) and [TomasUribe](https://github.com/TomasUribe) for features, fixes and Frame Tap
- [Xortroll](https://github.com/Xortroll) / [uLaunch](https://github.com/Xortroll/uLaunch) for inspiration and early help
- Translators, including [@Kobuhor](https://github.com/Kobuhor) (Hungarian)
- Theme and icon creators via [SwitchU-Themes](https://github.com/PoloNX/SwitchU-Themes)
- Community testers and PR authors across the release history
- Lock screen look and password, the zoom out of a game, non-blocking texture uploads, custom game names, the glass effects switch and the chip temperature reading come from [HomeNX](https://github.com/ad3333m/homenx) by ad3333m (GPL-3.0); its lock screen is by PowerCmptr

## 📄 License

GNU General Public License v3.0. See [LICENSE](https://github.com/PoloNX/SwitchU/blob/master/LICENSE).
