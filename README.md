# AC Basketball Scores

Plugin nativo para OBS Studio que muestra **un partido de baloncesto en vivo**: el marcador con los escudos, la cancha con cada tiro, el relato en español, las estadísticas, la probabilidad de victoria y la tabla de posiciones. Pensado para directos de reacción: tu audiencia sigue el partido con datos, sin transmitir la imagen.

[English](README.en.md)

## Funciones

- **Liga → Partido**: NBA, WNBA, NBA G League, NCAA (masculino y femenino), NBL Australia, FIBA, Juegos Olímpicos y NBA Summer League.
- **En vivo ahora**: «🔴 En vivo ahora (todas las ligas)» lista solo los partidos que se están jugando en este momento, con su liga. Los que están en el descanso o entre cuartos siguen en la lista.
- **Partido fijo o automático**: elige un partido, o «Automático» para mostrar el que está en vivo (si no hay, el último resultado durante unas horas y luego el próximo).
- **9 fuentes**, cada una por separado en «Fuentes → +»:
  - **Baloncesto · Marcador**: 6 diseños (Clásico, Estadio, Choque, Tarjeta, Flotante y Limpio), con cuarto y reloj: «3C 5:32», «DESCANSO», «FINAL».
  - **Baloncesto · Cancha de tiros**: cada tiro donde se lanzó (anotado o fallado, los triples marcados), el último con su etiqueta y el balón volando al aro. Vista desde arriba o en perspectiva de estadio.
  - **Baloncesto · Relato en vivo**: cada jugada en español («¡Triple de Stephen Curry a 7,6 m! Asistencia de Draymond Green.»).
  - **Baloncesto · Estadísticas del partido**: tiros de campo, triples, tiros libres, rebotes, asistencias, robos, tapones y pérdidas.
  - **Baloncesto · Marcador por cuartos**: puntos de cada cuarto (o mitad en la NCAA) y prórrogas, con el récord de cada equipo.
  - **Baloncesto · Probabilidad de victoria**: la gráfica de todo el partido; si la liga no la publica, la diferencia en el marcador.
  - **Baloncesto · Líderes del partido**: puntos, rebotes y asistencias de cada equipo, con foto.
  - **Baloncesto · Tabla de posiciones**: la conferencia del partido, con sus dos equipos resaltados.
  - **Baloncesto · Resultados de la jornada**: los partidos del día en la liga.
- **Dock de repeticiones** (**Ver → Paneles → Baloncesto · Repeticiones**): vuelve a cualquier jugada del partido y la Cancha de tiros la repite con el balón volando al aro, mientras el Relato, la Probabilidad de victoria y el Marcador por cuartos vuelven a ese momento con su marcador de entonces. Botones primera, anterior, repetir, siguiente y «VIVO»; línea del partido dividida en cuartos con los triples marcados (clic en un momento); filtros Todas, Canastas, Triples, Fallos y Tapones/Robos; velocidad del balón; repetición automática de cada triple y de las canastas de los últimos 2 minutos (vuelve al vivo a los 8 s); marca «REPETICIÓN · 4C 1:32» opcional; atajos de teclado en **Ajustes → Atajos**; y el botón para apoyar en Ko-fi.
- **Fuentes conectadas**: con la casilla «Conectar con las demás fuentes de baloncesto», al cambiar el partido en una fuente cambian todas.
- **Se actualiza solo**: al abrir OBS revisa si hay versión nueva, muestra sus novedades y la instala al reiniciar. También en **Herramientas → AC Basketball Scores: Buscar actualizaciones**.

## Instalación

Descarga el archivo de tu sistema desde [Releases](https://github.com/alejox/obs-basketball-scores/releases) y sigue `INSTALL.txt`:

- **Windows**: cierra OBS y extrae la carpeta `obs-basketball-scores` en `C:\ProgramData\obs-studio\plugins\`.
- **macOS** (Apple Silicon, macOS 13+): cierra OBS y copia `obs-basketball-scores.plugin` en `~/Library/Application Support/obs-studio/plugins/`. No está notarizado: si macOS lo bloquea, ejecuta `xattr -dr com.apple.quarantine ~/Library/Application\ Support/obs-studio/plugins/obs-basketball-scores.plugin`.
- **Linux**: `tar -xzf obs-basketball-scores-*-linux-x86_64.tar.gz -C ~/.config/obs-studio/plugins`

Luego en OBS: **Fuentes → + → Baloncesto · …**.

## Datos

Marcadores, jugadas, escudos y fotos vienen de la API pública de ESPN. No necesita clave ni cuenta. Es una API no oficial: si cambia, el plugin puede dejar de leer partidos hasta una actualización. La cancha de tiros muestra dónde se lanzó cada tiro registrado; no es el movimiento real del balón.

## Compilar

Igual que los demás plugins de alejox (plantilla obs-plugintemplate):

```bash
cmake --preset linux-x86_64        # o windows-x64 / macos
cmake --build --preset linux-x86_64
```

Tests del núcleo (sin OBS ni Qt):

```bash
cmake -S tests -B build_tests
cmake --build build_tests
ctest --test-dir build_tests --output-on-failure
```

## Publicar una versión

1. Agrega la sección `## <versión>` a `CHANGELOG.md` (con `### Español` y `### English`): es lo que el aviso de actualización muestra.
2. Sube la versión en `buildspec.json` y súbelo a `main`. El workflow **Release** compila Windows, macOS y Linux y publica la Release `v<versión>`.

¿Te sirve? [Invítame un café en Ko-fi](https://ko-fi.com/alejoxcode).

Licencia GPL-2.0, como OBS Studio.
