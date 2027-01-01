# gh-updater

[English](README.md) | [日本語](README.md#日本語) | [中文](README.zh.md) | [한국어](README.ko.md) | **Español**

> Este documento es una traducción automática; en caso de discrepancia, prevalecen las versiones en inglés y japonés.

Un actualizador genérico de lanzamientos de GitHub que se ejecuta
en la propia Switch 2 (homebrew de kaiHEN). Descarga los archivos
de los lanzamientos por HTTPS y los instala en la tarjeta SD, con
copia de seguridad y reversión. No hace falta PC ni andar sacando
la tarjeta SD.

## Funciones

- Se abre en una pantalla principal de navegador de GitHub. La
  búsqueda por palabra clave, la introducción directa de URL y
  los marcadores pueden alimentar directamente la lista de
  candidatos de actualización
- Interfaz gráfica (visualización en japonés / English, compatible
  con cruceta / stick / táctil). Recurre a una interfaz de texto
  en entornos donde el framebuffer no está disponible
- Cambio de canal estable / prelanzamiento (β・α) (botón X)
- Comprobación de actualizaciones de todas las herramientas
  (botón X; no instala nada)
- **Autoactualización**: el propio gh-updater puede actualizarse
  desde los lanzamientos de este repositorio (véase
  «Autoactualización» más abajo)
- Fuente: Noto Sans CJK JP incluida (OFL). También puedes usar tu
  propio archivo de fuente
  (`sdmc:/switch/gh-updater/font.ttf`) (véase más abajo)
- **Gestor de copias de seguridad** (pantalla principal): enumera
  y elimina las copias de seguridad de todas las herramientas, y
  permite fijar un límite de retención por herramienta
  (ilimitado/3/5/10)
- **Gestor de archivos** (pantalla principal): explora la tarjeta
  SD, renombra, copia, mueve, elimina y crea carpetas. El entorno
  activo (`/kaihen`, `hbmenu.nro`) y la propia carpeta de
  gh-updater están protegidos
- Todas las listas se desplazan (mantener pulsada la cruceta,
  stick, barra de desplazamiento, indicador de posición). Los
  nombres largos se desplazan horizontalmente (marquesina) solo
  en la fila seleccionada, para poder leer el final
- Los ajustes predefinidos integrados solo cubren **herramientas
  que NO se pueden instalar mediante brewstore** (nx2-flow /
  S2-Loader / SeedSwap / HEN Switcher). Lo que esté en brewstore
  debe instalarse desde allí. No hay restricciones para las
  herramientas que añadas tú mismo mediante búsqueda o URL

## Ajustes de idioma

Elige japonés o English desde «Language» en la pantalla
principal. Al moverte arriba/abajo se previsualiza la elección al
momento; A confirma y B revierte. La selección se registra en la
línea `# gh-updater: lang=<ja|en>` de `tools.txt` y se aplica en
el siguiente inicio. Sin línea lang, decide el idioma de la
consola (consola en japonés = japonés, en caso contrario
inglés). Un ajuste explícito siempre tiene prioridad.

## Instalación

1. Descarga `gh-updater.nro` desde los lanzamientos y cópialo a
   `/switch/` en la tarjeta SD
2. Inicia kaiHEN y abre gh-updater desde hbmenu
3. En la primera ejecución, la lista de herramientas
   `/switch/gh-updater/tools.txt` se crea automáticamente

## Requisitos previos (conexión de red)

Antes de conectar la consola a Wi-Fi, configura 90DNS.

- DNS primario: `163.172.141.219`
- DNS secundario: `207.246.121.77` (para Asia/Oceanía)
- Desactiva IPv6 o bloquéalo introduciendo `::` en ambos campos
  de DNS IPv6

Los únicos destinos de conexión son github.com /
api.github.com y la CDN de GitHub. Aun así, conectar la consola
a la red conlleva sus propios riesgos (actualizaciones, baneos).
Úsalo bajo tu propia responsabilidad.

## Autoactualización

El propio gh-updater está incluido en la lista de candidatos de
actualización. Se distribuye preconfigurado con el repositorio
oficial Garnet0115/gh-updater, así que la autoactualización
funciona sin configuración adicional.

`tools.txt` contiene desde el principio la siguiente línea:

```
# gh-updater: self_repo=Garnet0115/gh-updater
```

Si haces un fork y quieres actualizar desde tu propio
repositorio, reescribe esta línea con tu propio `owner/repo` y
reinicia gh-updater (el lanzamiento debe contener un archivo con
el nombre fijo `gh-updater.nro`). Solo mientras `self_repo`
contenga un valor no válido mostrará «自己更新: 要設定»
(autoactualización: necesita configuración) y no descargará nada.
La actualización sigue el mismo flujo que una herramienta normal;
reinicia gh-updater cuando termine y estarás en la nueva versión.

## Fuente

Elige la fuente de visualización desde «Font settings» en la
pantalla principal (vista previa en vivo con arriba/abajo, A para
confirmar; la selección se guarda como
`# gh-updater: font=<id>` en `tools.txt`).

La única fuente incluida es Noto Sans CJK JP (licencia OFL; texto
de la licencia en `tools/licenses/`). Su juego de caracteres se
extiende más allá de ASCII, kana y puntuación hasta todos los
kanji de nivel 1 de JIS X 0208 (2965 caracteres), de modo que el
texto externo, como las descripciones de repositorios de GitHub,
se muestra casi por completo.

- `noto` — Noto Sans CJK JP (estándar, incluida)
- `custom` — tu propio archivo de fuente (véase más abajo)

M PLUS 1p / BIZ UDPGothic / Zen Maru Gothic, incluidas hasta
v1.0.3, se retiraron en v1.0.4 para evitar el aumento de tamaño
por la ampliación del juego de caracteres. Si queda un nombre de
fuente antiguo en `tools.txt`, recurrirá a Noto automáticamente.
Para usar UDP o similar, coloca ese archivo de fuente como
fuente personalizada.

Fuente personalizada (`custom`): coloca tu propio archivo de
fuente en `sdmc:/switch/gh-updater/font.ttf` (`font.otf` /
`font.ttc` también funcionan; para TTC se usa la primera cara) y
pasará a ser seleccionable. Los datos de glifos se generan en
tiempo de ejecución con stb_truetype. Si el archivo falta o está
dañado, recurrirá a Noto.

Las fuentes comerciales como Hiragino o Meiryo UI no están
incluidas, ya que no pueden incluirse ni redistribuirse. Si
quieres usar BIZ UDPGothic, Hiragino, Meiryo UI o similar,
coloca tu propia copia en la ubicación anterior (solo para uso
personal).

El texto está horneado exactamente en los tamaños que dibuja la
interfaz (24/28/32/36/42/46 px), así que no hay desenfoque por
escalado.

## Gestor de copias de seguridad

Desde «Backup manager» en la pantalla principal, puedes enumerar
todas las copias de seguridad bajo
`/switch/gh-updater-backup/` (incluida la antigua ubicación de
copias de nx2-flow, `/switch/nx2-flow-updater-backup/`) con
nombre de herramienta, fecha/hora y tamaño. Y (o A) elimina una
entrada tras confirmar su ruta y tamaño.

X recorre el límite de retención por herramienta entre ilimitado
(por defecto) → 3 → 5 → 10. **La copia de seguridad más reciente
de cada herramienta está exenta del límite**; el límite solo se
aplica a las más antiguas (con un límite de 3, quedan la más
reciente más hasta 3 antiguas). Al bajar el límite, las antiguas
se eliminan tras confirmar cuántas se van a quitar. La misma
limpieza también se ejecuta justo después de una actualización
correcta (la copia creada por esa actualización, o de la que
dependía, queda excluida de la limpieza). El ajuste se registra
en la línea `# gh-updater: backup_cap=<0|3|5|10>` de
`tools.txt`. La eliminación está estrictamente limitada a las
carpetas de copia directamente bajo las dos ubicaciones de
copias anteriores. El botón Y en la pantalla de detalle de la
herramienta (restaurar la copia más reciente) funciona como
antes.

## Gestor de archivos

Desde «File manager» en la pantalla principal, puedes explorar la
tarjeta SD (`sdmc:/`). Carpetas primero, ordenadas por nombre,
con visualización de tamaño, fecha/hora y espacio libre. A abre
una carpeta (en un archivo, el menú de acciones), X abre el menú
de acciones (renombrar / copiar / mover / eliminar), Y crea una
carpeta nueva y B sube un nivel. Copiar y mover permiten elegir
la carpeta de destino, con visualización de progreso,
comprobación de espacio libre y confirmación de sobrescritura.
Renombrar y carpeta nueva usan el teclado del sistema (o el
teclado integrado si no se puede abrir).

**Protección** (por defecto: activada): el entorno activo
`/kaihen`, `hbmenu.nro` y la propia carpeta de gh-updater,
`/switch/gh-updater`, no se pueden eliminar, mover ni renombrar,
y no se pueden usar como destino de copia (copiar desde una
ubicación protegida sí está permitido). El botón Menos activa o
desactiva la protección. Desactivarla, y operar sobre un objetivo
protegido mientras está desactivada, muestran una confirmación
fuerte que detalla la ruta. El ajuste se registra en la línea
`# gh-updater: filer_protect=<on|off>` de `tools.txt`. Otras
ubicaciones relacionadas con aplicaciones homebrew, como bajo
`/switch`, también muestran una confirmación de advertencia antes
de la operación. Las rutas están confinadas al interior de
`sdmc:/`, y cosas como `..` se rechazan.

Ten en cuenta que el proceso de instalación del propio
actualizador sigue sin escribir nunca en `kaihen/` ni en
`nx2-flow/compat/`, como antes. El gestor de archivos solo
realiza operaciones que selecciones explícitamente en pantalla.

## Diseño de seguridad

- Las descargas se obtienen completas en un archivo temporal y se
  verifican (HTTP 200, coincidencia de tamaño, el zip se abre y
  contiene los archivos requeridos, magic NRO0 para .nro) antes
  de extraer. Si algo falla por el camino, tu entorno actual se
  queda como está
- Antes de sobrescribir, los archivos actuales del programa se
  apartan en `/switch/gh-updater-backup/<tool>/<version>/`; si la
  copia de seguridad falla, la propia instalación se aborta. El
  botón Y restaura la copia más reciente
- La extracción del zip permanece dentro del prefijo de carpeta
  permitido de cada herramienta. Las rutas bajo `kaihen/`, bajo
  `nx2-flow/compat/`, las rutas absolutas y las rutas que
  contienen `..` se rechazan siempre, diga lo que diga la
  configuración
- Cada archivo se escribe con un nombre temporal y se renombra
  tras una comprobación de tamaño. Solo se eliminan sus propios
  archivos temporales
- TLS usa el servicio ssl de la consola (el almacén de confianza
  del sistema), verificando la CA, el nombre de host y la fecha
- Las comprobaciones de lanzamientos estables básicamente no usan
  la API de GitHub (la redirección de releases/latest más la
  construcción de la URL del archivo). Solo los prelanzamientos y
  la búsqueda usan la API
- Los registros se añaden a `/switch/gh-updater.log`

## Añadir herramientas

Añadir mediante búsqueda, URL o marcadores es la forma fácil.
Para escribir una a mano, añade un bloque `[tool]` a
`/switch/gh-updater/tools.txt` y reinicia. Para detalles del
formato, véanse los comentarios al principio de tools.txt y el
README distribuido.

## Compilación

Se requieren devkitPro + ounce-devkit (para Switch 2).

```sh
export DEVKITPRO=/opt/devkitpro
make
```

Configuración usada durante el desarrollo:

- devkitA64 r29.2, switch-tools, switch-zlib (minizip incluido)
- libounce 20261127 / libkaihen 20261201.1 (paquetes oficiales de
  ouncebrew)

Regenerar el atlas de fuentes (normalmente no hace falta;
`source/font_data.h` viene pregenerado):

```sh
python3 tools/make_font.py
```

Pruebas del lado del host (análisis de configuración, análisis de
lanzamientos, comprobaciones de seguridad, etc.):

```sh
cd tests && cc -I../source -o host_test host_test.c && ./host_test
```

## Historial

v1.0.0 fue el primer lanzamiento público (el último es v1.0.5).
Las compilaciones de desarrollo anteriores (2026-12-15–16) se
conservan como versiones beta en [CHANGELOG.md](CHANGELOG.md).

## Créditos

- ouncebrew (kaiHEN / libounce / ounce-devkit)
- Fuente incluida: Noto Sans CJK JP (SIL Open Font License 1.1;
  véase `tools/licenses/`)
- stb_truetype (Sean Barrett, dominio público/MIT)
- Los autores de las herramientas que actualiza (nx2-flow,
  S2-Loader, SeedSwap, HEN Switcher y otros)

## Sobre el autor

Vivo en Japón y me llamo a mí mismo un hombre de ideas. Creo que tengo curiosidad e imaginación, pero no sé programar nada, así que dejo esa parte a mi fiable compañero. Respeto a los pioneros de todo el mundo. Y por favor, enviadme vuestras opiniones y cualquier caso límite que notéis: cuantos más, mejor.

## Licencia

GPL-3.0-or-later ([LICENSE](LICENSE)).
