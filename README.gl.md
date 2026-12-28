[![Ver o tráiler](docs/pictures/trailer.webp)](../../releases/download/v0.1.0/Arela-0.1.0-trailer.mp4)

# Arela

[English](README.md) · [Español](README.es.md)

Voa pola costa real de Galicia, de Vilarrube ao cabo Ortegal: os cantís da Capelada, dos máis altos de Europa, Cedeira e a
súa ría. Es Nor, un mascato; ou Rai, un falcón peregrino; ou Bris, unha gaivota. Non hai nada que gañar. Déixate caer desde o
alto do cantil, entra no mar coma unha frecha, agarda nunha rocha a que se poña o sol.

É de balde, e non ten anuncios, contas nin compras.

![Nor ao pasar a baliza das Pedras de Media Mar](docs/pictures/start.jpg)

![Nor en picado xunto aos cantís](docs/pictures/dive.jpg)

![Rai sobre Cedeira](docs/pictures/cedeira.jpg)

![Bris nun temporal](docs/pictures/storm.jpg)

## Descargar e xogar

Os ficheiros están en [Releases](../../releases).

**Windows** (10 ou 11, 64 bits): descarga `Arela-0.1.0-windows-setup.exe` e ábreo. Tarda pouco
máis dun minuto, só para o teu usuario e sen pedir administrador, e quítase coma calquera outro programa.

O xogo non está asinado, así que Windows pode dicir que «protexeu o teu PC»: preme en *Máis información* e despois en *Executar igualmente*. Faino só se
colliches o ficheiro desta páxina. Para comprobalo, compara o que di `certutil -hashfile <ficheiro> SHA256` con `SHA256SUMS`.

**Windows, portátil**, sen instalar nada: `Arela-0.1.0-windows-x64-portable.7z`. Extráeo enteiro e abre `Arela.exe`.
Un Windows 11 recente sabe extraelo; se o teu non sabe, usa [7-Zip](https://www.7-zip.org), que é de balde.

**Linux** (64 bits, glibc 2.28 ou posterior). Descomprímeo e abre `Arela.sh`:

```sh
tar xf Arela-0.1.0-linux-x86_64.tar.xz
Arela-0.1.0/Arela.sh
```

Precisa o controlador Vulkan da túa tarxeta gráfica; case todos os escritorios xa o teñen. `./add-to-menu.sh` pon o xogo no
menú do teu escritorio, e `./add-to-menu.sh remove` quítao.

**Linux con Flatpak**. Descarga `Arela-0.1.0.flatpak` (2,06 GB) e ábreo, ou nunha terminal:

```sh
flatpak install --user Arela-0.1.0.flatpak
```

A primeira vez pide Flathub e descarga a contorna de escritorio freedesktop (uns 300 MB), e despois Arela está no
menú do teu escritorio. `flatpak uninstall --delete-data io.github.dvilelaf.Arela` quítao, cos seus axustes.

O primeiro arranque é lento: 47 segundos no noso PC modesto con Windows, e no teu pode ser máis. Despois, uns 24.

## Controis

|  | Mando | Teclado e rato |
|---|---|---|
| Voar | Panca esquerda | Rato, `A` e `D` |
| Bater as ás | `RT` | `W` |
| Picar | `LT` | Espazo |
| Frear | `LB` | `S` |
| Acrobacia | `RB` | Maiús |
| Pousar e despegar | `A` | Clic |
| Ollar arredor | Panca dereita | Clic dereito, mantido |
| Achegar ou afastar a vista | Premer a panca dereita | Roda do rato |
| Contemplar | `Y` | `C` |
| Volver atrás | `B` | `R` |
| Cambiar a hora | Cruceta arriba ou abaixo | `Q` |
| Cambiar o tempo | Cruceta esquerda ou dereita | `E` |
| Nomes do lugar | View | `N` |
| Cambiar de ave | Na pausa | `B` |
| Música |  | `M` |
| Pausa | Start | Esc |

## Que ordenador precisa

Probámolo en dous ordenadores:

| | Recomendado | Modesto |
|---|---|---|
| Tarxeta gráfica | Radeon RX 6800 XT, 16 GB | GeForce GTX 1660, 6 GB |
| Procesador e memoria | Ryzen 7 7700X, 30 GB | Core i5-9600K, 16 GB |
| Sistema | Linux | Windows 10 |
| Pantalla | 4K | 1920x1080 |
| Imaxes por segundo | 60 case todo o tempo | 62 sobre o mar e 61 pola costa, as dúas de noite; sobre Cedeira, 54 de día e 53 de noite |
| Chegou a ocupar | 6,1 GB de memoria de vídeo | 5,0 GB de memoria de vídeo, 6,1 GB de memoria |

No modesto, os momentos máis lentos quedan entre 39 e 52. Con menos
ca iso, non o sabemos. Precisas tamén:

- Vulkan (Linux) ou Direct3D 12 con Shader Model 6.6 (Windows).
- Cunha tarxeta de 6 GB recoméndase 1920x1080: en 4K, unha GTX 1660 dá unhas 30 imaxes por segundo, con tiróns.
- Uns 3 GB de disco; un SSD, se podes.

O xogo debuxa por dentro 1080 liñas como moito, e menos cando a tarxeta non chega: non hai calidade que escoller. Unha
tarxeta con menos de 7 GB propios leva tamén, por si soa, luz e efectos algo máis sinxelos.
Se o probas noutro ordenador, cóntanos como vai.

## Fallos coñecidos

- Nalgúns sitios preto do mar hai pequenos tiróns.
- Con temporal, a escuma contra algúns illotes pode parecer un bloque branco e duro.
- A auga cambia de cor de golpe baixo a ponte de Cedeira.
- A rocha da Herbeira ten manchas de bordo duro.
- A punta dun peirao métese na estrada na ponte nova de Cedeira.
- Non revisamos os ríos de preto de Ortigueira.
- En Windows só funcionan por si sós os mandos do tipo Xbox; para os demais, usa Steam Input.
- As casas teñen a planta e a altura das reais, pero paredes, tellados e ventás son inventados. Non é un mapa: non navegues con el.

## Construílo

Está feito con Unreal Engine 5.9, e case todo o que ves fano os scripts. Está en [docs/building.md](docs/building.md), en inglés.

## Créditos e licenzas

Un xogo de David, de Toxolabs, escrito con Claude. O código é MIT; os nosos modelos, música e imaxes, CC BY 4.0. Algunhas
cousas teñen outra licenza: [LICENSE-ASSETS.md](LICENSE-ASSETS.md). O terreo é do Instituto Geográfico Nacional, e a estatua de
Cedeira, obra de Guillermo Feal Otero. Todos os demais, co noso agradecemento, en [NOTICES.md](NOTICES.md).

Arela uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of
America and elsewhere.
