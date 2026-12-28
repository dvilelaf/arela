[![Ver el tráiler](docs/pictures/trailer.webp)](../../releases/download/v0.1.0/Arela-0.1.0-trailer.mp4)

# Arela

[English](README.md) · [Galego](README.gl.md)

Vuela por la costa real de Galicia, de Vilarrube al cabo Ortegal: los acantilados de A Capelada, de los más altos de Europa,
Cedeira y su ría. Eres Nor, un alcatraz; o Rai, un halcón peregrino; o Bris, una gaviota. No hay nada que ganar. Déjate caer
desde lo alto del acantilado, entra en el mar como una flecha, espera en una roca a que se ponga el sol.

Es gratis, y no tiene anuncios, cuentas ni compras.

![Nor al pasar la baliza de Pedras de Media Mar](docs/pictures/start.jpg)

![Nor en picado junto a los acantilados](docs/pictures/dive.jpg)

![Rai sobre Cedeira](docs/pictures/cedeira.jpg)

![Bris en un temporal](docs/pictures/storm.jpg)

## Descargar y jugar

Los ficheros están en [Releases](../../releases).

**Windows** (10 u 11, 64 bits): descarga `Arela-0.1.0-windows-setup.exe` y ábrelo. Tarda poco
más de un minuto, solo para tu usuario y sin pedir administrador, y se quita como cualquier otro programa.

El juego no está firmado, así que Windows puede decir que «protegió su PC»: pulsa *Más información* y luego *Ejecutar de todas formas*. Hazlo solo si has
cogido el fichero de esta página. Para comprobarlo, compara lo que dice `certutil -hashfile <fichero> SHA256` con `SHA256SUMS`.

**Windows, portátil**, sin instalar nada: `Arela-0.1.0-windows-x64-portable.7z`. Extráelo entero y abre `Arela.exe`.
Un Windows 11 reciente sabe extraerlo; si el tuyo no sabe, usa [7-Zip](https://www.7-zip.org), que es gratis.

**Linux** (64 bits, glibc 2.28 o posterior). Descomprímelo y abre `Arela.sh`:

```sh
tar xf Arela-0.1.0-linux-x86_64.tar.xz
Arela-0.1.0/Arela.sh
```

Necesita el controlador Vulkan de tu tarjeta gráfica; casi todos los escritorios ya lo tienen. `./add-to-menu.sh` pone el
juego en el menú de tu escritorio, y `./add-to-menu.sh remove` lo quita.

**Linux con Flatpak**. Descarga `Arela-0.1.0.flatpak` (2,06 GB) y ábrelo, o en una terminal:

```sh
flatpak install --user Arela-0.1.0.flatpak
```

La primera vez pide Flathub y descarga el entorno de escritorio freedesktop (unos 300 MB), y luego Arela está en el
menú de tu escritorio. `flatpak uninstall --delete-data io.github.dvilelaf.Arela` lo quita, con sus ajustes.

El primer arranque es lento: 47 segundos en nuestro PC modesto con Windows, y en el tuyo puede ser más. Después, unos 24.

## Controles

|  | Mando | Teclado y ratón |
|---|---|---|
| Volar | Palanca izquierda | Ratón, `A` y `D` |
| Batir las alas | `RT` | `W` |
| Caer en picado | `LT` | Espacio |
| Frenar | `LB` | `S` |
| Acrobacia | `RB` | Mayús |
| Posarse y despegar | `A` | Clic |
| Mirar alrededor | Palanca derecha | Clic derecho, mantenido |
| Acercar o alejar la vista | Pulsar la palanca derecha | Rueda del ratón |
| Contemplar | `Y` | `C` |
| Volver atrás | `B` | `R` |
| Cambiar la hora | Cruceta arriba o abajo | `Q` |
| Cambiar el tiempo | Cruceta izquierda o derecha | `E` |
| Nombres del lugar | View | `N` |
| Cambiar de ave | En la pausa | `B` |
| Música |  | `M` |
| Pausa | Start | Esc |

## Qué ordenador necesita

Lo hemos probado en dos ordenadores:

| | Recomendado | Modesto |
|---|---|---|
| Tarjeta gráfica | Radeon RX 6800 XT, 16 GB | GeForce GTX 1660, 6 GB |
| Procesador y memoria | Ryzen 7 7700X, 30 GB | Core i5-9600K, 16 GB |
| Sistema | Linux | Windows 10 |
| Pantalla | 4K | 1920x1080 |
| Imágenes por segundo | 60 casi todo el tiempo | 62 sobre el mar y 61 por la costa, las dos de noche; sobre Cedeira, 54 de día y 53 de noche |
| Ha llegado a ocupar | 6,1 GB de memoria de vídeo | 5,0 GB de memoria de vídeo, 6,1 GB de memoria |

En el modesto, los momentos más lentos quedan entre 39 y 52. Con
menos que eso, no lo sabemos. Necesitas también:

- Vulkan (Linux) o Direct3D 12 con Shader Model 6.6 (Windows).
- Con una tarjeta de 6 GB se recomienda 1920x1080: en 4K, una GTX 1660 da unas 30 imágenes por segundo, con tirones.
- Unos 3 GB de disco; un SSD, si puedes.

El juego dibuja por dentro 1080 líneas como mucho, y menos cuando la tarjeta no llega: no hay calidad que elegir. Una
tarjeta con menos de 7 GB propios lleva también, por sí sola, luz y efectos algo más sencillos.
Si lo pruebas en otro ordenador, cuéntanos cómo va.

## Fallos conocidos

- En algunos sitios cerca del mar hay pequeños tirones.
- Con temporal, la espuma contra algunos islotes puede parecer un bloque blanco y duro.
- El agua cambia de color de golpe bajo el puente de Cedeira.
- La roca de A Herbeira tiene manchas de borde duro.
- La punta de un muelle se mete en la carretera en el puente nuevo de Cedeira.
- No hemos revisado los ríos de cerca de Ortigueira.
- En Windows solo funcionan por sí solos los mandos del tipo Xbox; para los demás, usa Steam Input.
- Las casas tienen la planta y la altura de las reales, pero paredes, tejados y ventanas son inventados. No es un mapa: no navegues con él.

## Construirlo

Está hecho con Unreal Engine 5.9, y casi todo lo que ves lo hacen los scripts. Está en [docs/building.md](docs/building.md), en inglés.

## Créditos y licencias

Un juego de David, de Toxolabs, escrito con Claude. El código es MIT; nuestros modelos, música e imágenes, CC BY 4.0. Algunas
cosas tienen otra licencia: [LICENSE-ASSETS.md](LICENSE-ASSETS.md). El terreno es del Instituto Geográfico Nacional, y la estatua
de Cedeira, obra de Guillermo Feal Otero. Todos los demás, con nuestro agradecimiento, en [NOTICES.md](NOTICES.md).

Arela uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of
America and elsewhere.
