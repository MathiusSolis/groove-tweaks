# groove-tweaks

> **Hecho con IA.** Todo el trabajo técnico de este repositorio lo hizo Claude, el asistente de IA de Anthropic: la
> ingeniería inversa, el código y la documentación. Trabajamos juntos sobre el juego en vivo: yo probé cada paso y
> decidí cómo tenía que quedar, y el resultado es lo que buscaba. No revisé el código en detalle; soy programador, pero
> no especialista en bajo nivel/x86 ni en mods de juegos. Por eso dejé aquí todo lo necesario para revisar, recompilar
> o mejorar el trabajo, por si alguien con esa experiencia quiere revisarlo o llevarlo más lejos.

[English](README.md) · **Español**

**groove-tweaks** hace que **El Emperador y sus locuras** (PC, 2001, Disney Interactive / Argonaut) se vea fluido a
tasas de cuadros altas y se adapte a cualquier pantalla, de 4:3 a 32:9.

## Qué hace

### Movimiento fluido a cualquier tasa de cuadros

El juego corre su lógica a 30 pasos por segundo, y su movimiento depende de eso: si se le quita el límite de cuadros,
todo el juego se acelera. El mod mantiene la lógica a 30 y dibuja cuadros extra entre paso y paso, mezclando el paso
anterior con el actual (interpolación). El juego se juega exactamente igual que antes, pero se mueve a la tasa de tu
pantalla.

Se mezcla: personajes y objetos (posición, giro, tamaño, animación), la cámara, las partículas, el HUD y los textos,
la pantalla de título, las pantallas de opciones y de cargar o guardar partida, y el mapa de selección de niveles.

- Cualquier tasa de 30 a 360. Usa la tasa de refresco de tu pantalla; un múltiplo de 30 (60, 90, 120, 180, 240) es lo
  más parejo. Las demás (75, 100, 144, 165) también funcionan, un poco menos parejas.
- Probado a 120 fps en una pantalla de 120 Hz.
- El menú de pausa se queda a 30 a propósito: ahí el juego está detenido y no hay nada que mezclar, y dibujarlo varias
  veces por paso hacía temblar sus letras.

### Pantallas anchas

El juego no trae soporte para pantallas anchas: en cualquier resolución dibuja una imagen 4:3 estirada a la pantalla.

| Problema | Con groove-tweaks |
|---|---|
| Vista 3D estirada en pantallas anchas | La vista original en altura, y más a los lados (Hor+) |
| HUD, textos, cuadro de diálogo y menús estirados | Con su forma, ubicados como en 4:3 |
| Humo, salpicaduras, estrellas y otros efectos estirados | Con su forma |
| Mapa de selección de niveles e imágenes de la pausa estirados | Con su forma |
| Pantallas de título, opciones y carga: su escenario termina pasado el borde de 4:3 y deja los lados en negro | La cámara se acerca lo justo para ocultarlo; se puede ajustar en el menú |

Probado a 3840x1080 (32:9) y 1440x1080 (4:3). La resolución se elige en el menú Opciones del propio juego, que lista
todas las que ofrece el sistema. Cambiarla se aplica al instante, sin reiniciar.

Algunas imágenes 2D se dibujaron solo tan anchas como lo que muestra una pantalla 4:3, así que en pantallas muy anchas
terminan antes del borde. Así se hizo el juego.

### Menú

Las opciones están en los **menús del propio juego**: **Groove Tweaks** en el menú de pausa (dentro de un nivel) y en
Opciones de la pantalla de título. Dentro de un nivel, el menú de pausa también suma **Salir al escritorio**.

| Opción | Qué hace |
|---|---|
| Interpolación | Tasa de cuadros: Nativo (los 30 originales) o de 60 a 360. |
| Proporción | Forma de la pantalla: Automática (según la resolución), Original 4:3 (estirada, como sin el mod), 16:10, 16:9, 21:9 o 32:9. Elegir una resolución en el menú del juego la devuelve a Automática. |
| Campo de visión | De 0,50 a 2,00. 1,00 es la vista original. |
| Configuración de cámara y FOV de los menús | Acercamiento y altura de la cámara en las pantallas de título, opciones y carga. Cada una muestra el valor por defecto para tu pantalla como «(por defecto)»; aceptar lo devuelve a ese valor. |

Izquierda y derecha cambian el valor. **Cada cambio se aplica al instante y se guarda en el `.ini`**, y lo que cambies
en el `.ini` se ve en el menú al instante. Por ahora los textos del menú están en español (ver
[Versión compatible](#versión-compatible)).

## Versión compatible

El juego solo se vendió en CD, en ediciones por región, y hoy no se vende en formato digital. groove-tweaks está hecho
para la **edición española** («Juego de acción El Emperador y sus locuras»):

| | |
|---|---|
| Archivo | `groove.exe`, 1.642.496 bytes |
| SHA-256 | `3b79cf09056896de49b47d41aed58d73dfaab6df9cf8f53ef7b5b89e8b35e11c` |
| Fecha de compilación | 2001-03-01 |

Las otras ediciones (la de EE. UU. y las demás europeas) traen otro `groove.exe`, así que el mod todavía no funciona
con ellas. Está planeado darles soporte. Cada arreglo revisa el código del juego antes de tocarlo, y si no coincide no
lo toca, así que en otra edición el mod no hace nada en vez de romper el juego; el log indica lo que no pudo aplicar.

## Instalación

Descarga `GrooveTweaks-1.0.zip` desde el [último release](https://github.com/MathiusSolis/groove-tweaks/releases/latest).
También puedes compilarlo tú (ver [Compilar desde el código](#compilar-desde-el-código)).

Requisitos:
- La edición española en CD, instalada (ver [Versión compatible](#versión-compatible)).
- Un cargador de ASI, que no viene en el zip: [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest),
  la versión de 32 bits ([descarga directa](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest/download/Ultimate-ASI-Loader.zip)).
  Cambia el nombre de su `dinput8.dll` a **`winmm.dll`** (el juego carga `winmm.dll`, no DirectInput 8).

Pasos:
1. Copia `winmm.dll`, `GrooveTweaks.asi` y `GrooveTweaks.ini` en la carpeta del juego, junto a `groove.exe`.
2. **Linux (Wine, Proton, Lutris):** Wine tiene que usar el `winmm.dll` de la carpeta. En Lutris, agrega la variable
   de entorno `WINEDLLOVERRIDES` = `winmm=n,b` en las opciones del juego (Opciones del sistema, Variables de entorno).
   Con Proton desde Steam, usa la opción de lanzamiento `WINEDLLOVERRIDES="winmm=n,b" %command%`.
3. Abre el juego. Junto al `.asi` aparece `GrooveTweaks.log`, por ejemplo:
   ```
   GrooveTweaks 1.0.0
   FrameRate = 120 (120 draws per second)
   Render hooked: extra draws by FrameRate
   Projection hooked: 3D view fits the screen
   2D on wide screens: 48 of 48 emitter calls hooked
   3D sprites on wide screens: 2 of 2 sites patched
   Particles on wide screens: 3 of 3 sites patched
   Bitmaps on wide screens: hooked
   Menu: "Groove Tweaks" row added to the pause menu
   Animation blending on
   ```

Para desinstalarlo, borra `GrooveTweaks.asi`.

Probado solo en **Linux** (CachyOS, Lutris con GE-Proton). En Windows debería funcionar igual, pero no se ha probado.
El juego funciona sin herramientas extra; no hace falta dgVoodoo2 ni otros envoltorios parecidos.

El mod no cambia la sincronización vertical: depende del juego, del sistema y del envoltorio que uses, si usas alguno.
Con la sincronización vertical activa, pon como tasa de cuadros la de refresco de tu pantalla.

Todavía no se ha jugado el juego de principio a fin con el mod, así que puede aparecer alguna pantalla que siga a 30 o
algún elemento 2D fuera de lugar. Si encuentras uno, ver [Errores y colaboración](#errores-y-colaboración).

## Ajustes (`GrooveTweaks.ini`)

Todo se puede cambiar también desde el menú del juego, y ambos coinciden siempre.

```ini
[GrooveTweaks]
FrameRate = 120
Aspect = auto
FOV = 1.0
TitleZoom = auto
TitleHeight = auto
OptionsZoom = auto
OptionsHeight = auto
LoadZoom = auto
LoadHeight = auto
```

| Clave | Significado |
|---|---|
| `FrameRate` | `native` (los 30 originales, sin interpolación) o de 30 a 360. |
| `Aspect` | `auto` (según la resolución), `original` (el 4:3 del juego, estirado) o una forma: `16:10`, `16:9`, `21:9`, `32:9`, cualquier `ancho:alto` o un número como `2.37`. |
| `FOV` | Multiplicador del campo de visión, de 0.5 a 2.0. `1.0` = la vista original. |
| `TitleZoom`, `OptionsZoom`, `LoadZoom` | Acercamiento de la cámara en las pantallas de título, opciones y carga. `auto` = el valor por defecto para tu pantalla (ninguno en 4:3), o un número (1 = sin acercamiento). |
| `TitleHeight`, `OptionsHeight`, `LoadHeight` | Altura de la cámara en esas pantallas: `auto`, o un número (+ sube, - baja). |

Elegir una resolución en el menú del juego devuelve `Aspect` y los seis valores de esas pantallas a `auto`.

## Compilar desde el código

En Arch / CachyOS:

```sh
sudo pacman -S mingw-w64-gcc python
make          # compila GrooveTweaks.asi
make dist     # dist/GrooveTweaks-1.0.zip: GrooveTweaks.asi, GrooveTweaks.ini, README.md, README.es.md, LICENSE
```

En otros sistemas sirve cualquier compilador i686 de MinGW-w64. Todo groove-tweaks está en `src/groovetweaks.c`.

## Cómo funciona (versión corta)

- **Interpolación:** se reemplaza la llamada que dibuja cada cuadro (0x41D853). Después de cada paso de lógica, el mod
  guarda el estado de cada personaje, la cámara, las partículas y la capa 2D, y dibuja varios cuadros que mezclan el
  paso anterior con el actual. Entre uno y otro devuelve lo que el dibujo cambia (la lista de dibujo 2D, su reserva de
  vértices, algunos contadores). La animación rígida se mezcla pieza por pieza (cada cuadro guarda una matriz por
  pieza del modelo).
- **Pantallas anchas:** la proyección 3D (0x402910) usaba una forma 4:3 fija; el reemplazo mantiene la vista vertical
  y abre la horizontal. El 2D se arma en un espacio de 512x240 y se estira a la pantalla: después de cada llamada de
  dibujo 2D, sus elementos nuevos se angostan hacia el centro de la pantalla. Las partículas y los efectos leen un
  factor de ancho dividido por la forma de la pantalla.
- **Menú:** se envuelve la función de entrada del menú de pausa para agregar las filas; las páginas son estructuras de
  menú del propio juego, con su fuente, sus sonidos y sus controles.

## Errores y colaboración

Si encuentras un error, algo que no funciona bien o un problema nuevo, abre un
[issue](https://github.com/MathiusSolis/groove-tweaks/issues) en este repositorio. Ayuda mucho indicar:
- en qué parte del juego pasa, y cuándo;
- tu resolución y tasa de cuadros, y si juegas en Windows o en Linux;
- si también pasa sin el mod;
- el archivo de log del mod (`GrooveTweaks.log`).

Si quieres arreglarlo tú, los pull requests son bienvenidos. La idea es reunir las mejoras aquí, para que le sirvan a
todos.

## Relacionados

Arreglos del mismo tipo para otros juegos:
- LEGO Piratas del Caribe: [pirates-tweaks](https://github.com/MathiusSolis/pirates-tweaks).
- LEGO Star Wars: The Complete Saga: [complete-tweaks](https://github.com/MathiusSolis/complete-tweaks).
- LEGO Star Wars II: [trilogy-tweaks](https://github.com/MathiusSolis/trilogy-tweaks).
- LEGO Star Wars (2005): [lsw-tweaks](https://github.com/MathiusSolis/lsw-tweaks).
- LEGO Indiana Jones: The Original Adventures: [indy-tweaks](https://github.com/MathiusSolis/indy-tweaks).
- LEGO Indiana Jones 2: The Adventure Continues: [indy-adventures-tweaks](https://github.com/MathiusSolis/indy-adventures-tweaks).
- LEGO Batman 2: DC Super Heroes: [lego-batman2-tweaks](https://github.com/MathiusSolis/lego-batman2-tweaks).
- The LEGO Movie Videogame: [lego-movie-tweaks](https://github.com/MathiusSolis/lego-movie-tweaks).
- LEGO Jurassic World: [lego-jurassic-world-tweaks](https://github.com/MathiusSolis/lego-jurassic-world-tweaks).
- LEGO Marvel's Avengers: [lego-marvel-avengers-tweaks](https://github.com/MathiusSolis/lego-marvel-avengers-tweaks).
- LEGO Marvel Super Heroes: [lego-marvel-super-heroes-tweaks](https://github.com/MathiusSolis/lego-marvel-super-heroes-tweaks).
- LEGO Harry Potter: Years 5-7: [lego-harry-potter-years-5-7-tweaks](https://github.com/MathiusSolis/lego-harry-potter-years-5-7-tweaks).
- LEGO Harry Potter Collection: [lego-harry-potter-collection-tweaks](https://github.com/MathiusSolis/lego-harry-potter-collection-tweaks).

## Créditos

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader), de ThirteenAG.
- Herramientas: Ghidra, capstone, gdb, GNU binutils / MinGW-w64.

## Licencia

GPL-3.0-only, ver [LICENSE](LICENSE). El Emperador y sus locuras y el juego pertenecen a sus respectivos dueños. Este
repositorio no contiene archivos del juego.
