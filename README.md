# audiocut

![audiocut con una selección y zoom](docs/screenshot.png)

`audiocut` es un recortador de audio de una sola ventana para Omarchy. Abre un
archivo, marca un intervalo en la onda, escúchalo y expórtalo sin convertir el
proyecto en un editor multipista.

## Modos de exportación

| Modo | Comportamiento |
| --- | --- |
| **Rápido** (predeterminado) | `ffmpeg -c:a copy`: copia los paquetes sin recodificar. Es el camino más rápido y no añade pérdida por codificación, pero el corte puede ajustarse al paquete más cercano según el códec y el contenedor. |
| **Preciso** (avanzado) | Decodifica el intervalo, aplica `atrim` y recodifica. Está pensado para cortes que deben respetar con más exactitud los tiempos marcados. |

La generación de la onda sí decodifica una copia reducida en memoria; no modifica
el archivo original. La exportación se escribe primero en un temporal junto al
destino y después se renombra atómicamente. El original nunca se sobrescribe.

## Uso

```sh
./build/audiocut
./build/audiocut open /ruta/a/audio.mp3
```

Abrir también está disponible con `Ctrl+O`. La exportación sugiere
`<nombre>_trimmed.<extensión>` junto al original.

## Atajos

| Tecla | Acción |
| --- | --- |
| `Space` | Reproducir o pausar la selección |
| `I` / `O` | Marcar inicio / fin en el cabezal |
| `←` / `→` | Mover el cabezal un segundo |
| `Shift+←` / `Shift+→` | Mover el cabezal cinco segundos |
| `Home` / `End` | Saltar al inicio / final de la selección |
| `Z` | Alternar zoom sobre la selección |
| `Ctrl+Z` | Deshacer |
| `Ctrl+Shift+Z` / `Ctrl+Y` | Rehacer |
| `Ctrl+O` | Abrir audio |
| `Ctrl+S` | Exportar |
| `Q` | Salir |
| `?` | Mostrar u ocultar la ayuda |

La barra de transporte permite ir al inicio o al final, reproducir y hacer
saltos de **1 segundo**. Los botones `−`/`+` de **Inicio** y **Final** ajustan
cada extremo en 0,1 segundos; con `Shift+clic` el paso es de 0,01 segundos.
Los tiradores **IN** y **OUT** de la onda se pueden arrastrar directamente,
también se puede arrastrar sobre la onda para crear una selección nueva.

En los diálogos de confirmación, la opción de cancelar recibe el foco inicial.
`Tab`/`Shift+Tab` o las flechas cambian de botón y la opción seleccionada se
resalta. `Enter`/`Space` activan el botón enfocado y `Escape` cancela. En el diálogo de salida, `Q` confirma y `K`
mantiene la edición; en el de apertura, `O` confirma y `K` cancela.

## Línea de comandos

Los comandos no necesitan pantalla y devuelven `0` o `1`:

```sh
./build/audiocut check --input audio.mp3 --json
./build/audiocut export --input audio.mp3 --output recorte.mp3 \
  --start 12.5 --end 37.2 --json
./build/audiocut export --input audio.mp3 --output recorte.mp3 \
  --start 12.5 --end 37.2 --precise --json
```

Sin `--precise`, `export` usa copia directa. Los errores van a `stderr`; con
`--json`, tanto el resultado como el error se emiten como JSON.

## Desarrollo

Dependencias: CMake, un compilador C++17, Qt 6 (Core, Gui, Qml, Quick,
QuickControls2, DBus, Multimedia y Test) y `ffmpeg`/`ffprobe`.

```sh
bin/build
bin/test
/usr/lib/qt6/bin/qmllint --unqualified disable src/*.qml
```

Las pruebas ejecutan la ventana real offscreen, comprueban los catálogos y
exportan WAV reales en los dos modos. Para probar la instalación local:

```sh
cmake --install build --prefix ~/.local
```

## Windows 11

El puerto nativo usa Qt 6/Widgets para los diálogos de archivos, el idioma de
interfaz de Windows (`uiLanguages`) y el estilo **FluentWinUI3** de Windows 11.
Omarchy conserva su estilo Material y su selector de idioma. El empaquetado
incluye FFmpeg junto al ejecutable. La compilación de desarrollo se publica sin
firma, por lo que Windows puede mostrar
una advertencia de SmartScreen. Al abrir la app, el actualizador comprueba si hay
una versión posterior y ofrece su enlace de descarga; **no instala nada
automáticamente**.

El instalador por usuario añade **«Recortar con Audiocut»** al menú contextual de
los archivos que Windows reconoce como audio y abre el seleccionado directamente.
En Windows 11 puede aparecer dentro de **«Mostrar más opciones»**. La entrada se
elimina al desinstalar la aplicación.

Las instrucciones de compilación, instalador por usuario y actualizador están en
[packaging/windows/README.md](packaging/windows/README.md).

## Licencia

MIT. Las partes adaptadas de Omacut conservan su atribución en el código y en
`NOTICE`.
