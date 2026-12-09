<!-- Bloque compartido: es el mismo en cristowo/SwitchU y cristowo/Switify. -->
# SwitchU + Switify (fork de cristowo)

Dos forks que funcionan juntos en la Switch:

| Repositorio | Fork de | Rama | Qué es |
| --- | --- | --- | --- |
| [cristowo/SwitchU](https://github.com/cristowo/SwitchU) | [PoloNX/SwitchU](https://github.com/PoloNX/SwitchU) | `master` | Menú HOME estilo Wii U, con música propia, Spotify y YouTube Music |
| [cristowo/Switify](https://github.com/cristowo/Switify) | [DomazinUS/Switify](https://github.com/DomazinUS/Switify) | `switchu` | Servicio en segundo plano de Switify, ajustado para SwitchU |

## Capturas

| HOME con el tema Luciérnagas | Iconos de varios tamaños |
| --- | --- |
| ![HOME con el tema Luciérnagas](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home.jpg) | ![Una página con iconos de varios tamaños](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home-page.jpg) |
| **Reproductor: canciones del menú** | **Reproductor: Spotify** |
| ![Reproductor con las canciones del menú](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/music-songs.jpg) | ![Reproductor con Spotify y sus playlists](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/music-spotify.jpg) |
| **Reproductor: YouTube Music** | **La canción en HOME** |
| ![Reproductor con YouTube Music y barras reales](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/music-youtube.jpg) | ![El icono de la canción arriba a la izquierda](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/home-music-tile.jpg) |
| **Tamaño del icono** | **Vistas de la cuadrícula** |
| ![Elegir el tamaño de un icono](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/icon-size.jpg) | ![La tira de vistas de la cuadrícula](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/grid-views.jpg) |
| **Pantalla de bloqueo con Spotify** | |
| ![Pantalla de bloqueo con barras de espectro](https://raw.githubusercontent.com/cristowo/SwitchU/master/screenshots/fork/lock-screen-spotify.jpg) | |

## Créditos

- **SwitchU**: [PoloNX](https://github.com/PoloNX) y sus colaboradores (GPL-3.0),
  entre ellos [bshurikan](https://github.com/bshurikan) (inicio de sesión y
  PlayGuard en el bloqueo, regalos para juegos nuevos, Flip-Grip y mucho más de
  las versiones 1.4 y 1.5). [uLaunch](https://github.com/Xortroll/uLaunch),
  de [Xortroll](https://github.com/Xortroll), inspiró el proyecto.
- **HomeNX y CardsNX**, de [ad3333m](https://github.com/ad3333m) (GPL-3.0):
  - de [HomeNX](https://github.com/ad3333m/homenx) vienen la pantalla de bloqueo y
    su contraseña, el zoom al salir de un juego, la subida de texturas sin bloqueo,
    los nombres de juego personalizados, el ajuste de efectos de cristal y la
    temperatura del chip. Su pantalla de bloqueo es de PowerCmptr;
  - de [CardsNX](https://github.com/ad3333m/CardsNX) vienen el diseño del
    reproductor de música, la fila de Dormir / Reiniciar / Apagar / Hekate, la
    transición al abrir los menús del sistema y los certificados raíz para HTTPS
    (de la lista de Mozilla).
- **YouTube Music**: el módulo en segundo plano es una adaptación de
  [Switube](https://github.com/dl3g0/Switube), de [dl3g0](https://github.com/dl3g0)
  (GPL-3.0-or-later), en la versión que HomeNX y CardsNX adaptaron.
- **Switify**: HiroshiYamauchi ([DomazinUS/Switify](https://github.com/DomazinUS/Switify)).
  La app es GPL-3.0-or-later y el overlay GPL-2.0-only. Usa
  [cspot](https://github.com/feelfreelinux/cspot) y bell, de feelfreelinux y
  colaboradores; el resto de dependencias está en `THIRD_PARTY_NOTICES.md` de Switify.
- **Hekate**: el botón Hekate reinicia en [hekate](https://github.com/CTCaer/hekate),
  de [CTCaer](https://github.com/CTCaer) (GPL-2.0).
- **Cambios de estos forks**: cristowo, desarrollados con Claude Code (Anthropic).

Todo el trabajo original pertenece a sus autores. Estos forks mantienen sus licencias.

## Qué cambia respecto a los originales

### SwitchU

- **Tres fuentes de música**: las canciones del menú, Spotify (con el servicio de
  Switify) y YouTube Music (con un módulo propio). Suena una sola a la vez y se
  cambia con L / R en el reproductor.
- **Reproductor**: el icono de música de arriba a la izquierda está siempre y abre
  un reproductor con un disco que gira con la carátula, progreso, controles,
  volumen, la lista de la fuente, búsqueda y barras de espectro reales (también
  con YouTube). Al cambiar de canción, unos puntos giran alrededor del disco hasta
  que la nueva suena, y el tiempo no corre hasta entonces.
- **YouTube Music**: cola, éxitos del momento y búsqueda, con la carátula del video
  recortada en cuadrado. Se pausa al suspender la consola y, al despertar, vuelve
  a la misma canción donde iba en cuanto hay internet.
- **Widgets de música**: "Reproduciendo" en 1x1, 2x1 y 2x2 (portada, canción,
  barras y progreso), y "Playlists de Spotify": una playlist de tu biblioteca que
  suena con A, sin abrir nada.
- **Pantalla de bloqueo** al despertar, con contraseña opcional, controles de música
  y barras de espectro. Con "Carátula en la pantalla de bloqueo", la funda del
  álbum ocupa el centro con un disco que asoma y gira; al cambiar de canción el
  disco entra en la funda y sale con la nueva. La música, la carátula, el icono de
  la canción y la música con la pantalla apagada se eligen por separado para cada
  fuente.
- **Panel L**: Dormir, Reiniciar, Apagar y Hekate (con confirmación).
- **Menús del sistema** (álbum, Mii, mandos, internet, usuarios): se abren con un
  fundido a negro y se vuelve con otro.
- **HOME**: iconos de 1x1 a 5x2 (cuadrados, horizontales y verticales), una vista
  de la cuadrícula por tamaño, "Mi orden" por cuadrícula, editor de páginas con +
  mantenido, carpetas con su propia cuadrícula, colores a elección y el logo como
  portada.
- **Temas**: cinco temas propios (Luciérnagas, Pantano de luciérnagas, Lluvia en el
  bosque, Nieve desde arriba, Luciérnagas verdes), rotación automática al azar o
  por hora, y efectos de lluvia y nieve.
- **Fluidez**: las carátulas cargan en segundo plano, volver a HOME desde un juego
  es más rápido, y guardar la configuración ya no congela el menú.
- **Al encender la consola** suena la música del tema desde su canción de HOME
  ("Wii U Home Menu"), aunque lo último haya sido Spotify.
- **Sin suspensión automática con música** (Ajustes, Suspensión; activada por
  defecto): mientras suena música en HOME o en la pantalla de bloqueo, la consola
  no se suspende sola.
- **Cerrar juego**: pide confirmación y cierra al instante, como el HOME original.
- **Fiabilidad**:
  - el menú elige su memoria según lo que queda libre;
  - se reconecta a la SD si el sistema le corta la sesión;
  - manda su log en vivo al daemon durante el arranque, así un fallo al iniciar queda registrado;
  - los logs viejos del daemon se borran por fecha.

### Switify (solo el servicio en segundo plano)

El detalle está en `SWITCHU-CHANGES.md` de Switify. En resumen:

- **`GetAudioLevels` (comando 38)**: 32 bandas del audio que suena, para las barras
  de SwitchU. Solo se calculan si alguien las pide.
- **`ReloadCurrent` (comando 39)**: tras suspender la consola, espera a que vuelva la
  sesión de Spotify y retoma la misma canción donde iba, en vez de saltarla.
- **Playlists fijadas en HOME** (comandos 40 a 43): el URI y la imagen de una
  playlist, y reproducirla por su URI.
- **Lo cargado sigue sonando al reconectar**: siempre hay unos 5 s de canción
  descargados por adelantado (10 s en calidad normal). Al despertar suena eso y,
  cuando vuelve la conexión, el mismo stream sigue desde el byte donde quedó: sin
  saltos y, si vuelve a tiempo, sin cortes. Si no puede, la canción se recarga en
  la posición exacta del decodificador. El estado lleva el flag
  `SwitifyStatusFlag_Reloading` (bit 8) mientras tanto.
- **Conexión al CDN más robusta**: una respuesta que no sea el rango pedido cierra
  la conexión y abre otra, en vez de arruinar las siguientes y cambiar de canción.
- **Cambiar rápido de canción ya no lo cierra**: una respuesta de Spotify para una
  canción ya saltada se descarta, en vez de escribir en memoria liberada.
- **Memoria a demanda**: el heap ya no es un bloque fijo de 4 MiB. Se toma en pasos
  de 2 MiB según se necesita, hasta el mismo máximo. El servicio cuenta contra la
  memoria del sistema, y con 4 MiB fijos abrir HOME sobre un juego podía agotarla:
  el menú se quedaba en negro.
- **Cuenta como applet** (`application_type: 2` en `switify-sysmodule.json`): su
  memoria sale del espacio de los applets, junto al menú y el daemon de SwitchU,
  que tiene decenas de MiB libres, y no de la memoria del sistema.
- **Errores del CDN**: un hueco en el audio ya no cambia de canción, y una página de
  error del CDN ya no se decodifica como audio.

## Cómo dependen uno del otro

- **SwitchU funciona sin Switify**, con sus canciones y con YouTube Music (su módulo
  se instala con SwitchU en `sdmc:/atmosphere/contents/420000000059544D/`). Para
  Spotify hace falta el servicio de Switify en
  `sdmc:/atmosphere/contents/4200000000535754/exefs.nsp`. También hay que haber
  iniciado sesión una vez con la app de Switify (NRO), porque el servicio reutiliza
  esas credenciales en `sdmc:/config/Switify/`.
- **Con el servicio oficial de Switify** Spotify también funciona, pero:
  - no hay barras de espectro reales;
  - tras suspender, la canción puede saltar o quedarse en silencio;
  - el heap fijo de 4 MiB puede dejar el sistema sin memoria al abrir HOME sobre un juego.
- **Este fork de Switify solo reemplaza el servicio en segundo plano**. El overlay
  y la app NRO oficiales siguen sirviendo tal cual: el servicio les responde igual
  y ellos ignoran los comandos y el flag nuevos.
- **El protocolo IPC está definido en dos sitios que deben coincidir**:
  `phase2/common/include/switify/ipc_protocol.h` en Switify y
  `projects/menu/src/core/SwitifyProtocol.hpp` en SwitchU. Un comando nuevo se añade
  en ambos.

### Compilar e instalar

- **SwitchU**: con xmake y devkitPro (ver "How to build" más abajo). `xmake install -o sd_out`
  deja en `sd_out/` la estructura de la SD, con el módulo de YouTube Music y los temas.
- **Servicio de Switify**: con devkitA64 r30 (GCC 16), como el oficial. Desde la raíz de Switify:

  ```
  cmake -S phase2/sysmodule -B phase2/build_engine -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake -DCMAKE_BUILD_TYPE=Release
  ninja -C phase2/build_engine switify-background-package
  ```

  Copia `phase2/build_engine/switify-background.nsp` como
  `sdmc:/atmosphere/contents/4200000000535754/exefs.nsp`.
- **Reinicia la consola** después de cambiar el daemon de SwitchU, el módulo de
  YouTube Music o el servicio de Switify.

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
