# Violín Virtual (C + GTK3)
![img1](/src/img3.png) 

Instrumento virtual escrito en C con interfaz GTK3: un violín dibujado con
Cairo y un teclado de dos octavas (C4–C6). Cada nota se sintetiza en tiempo
real con dos osciladores desafinados, vibrato, ruido de arco, filtro paso bajo
y reverb. Las teclas del teclado de la computadora son **totalmente
configurables** desde la propia interfaz y se guardan en un archivo de
configuración.

![img1](/src/img1.png)

## Características

- Síntesis polifónica (hasta 24 voces) de timbre de cuerda frotada.
- Salida de audio por ALSA (funciona con PulseAudio/PipeWire a través del
  dispositivo `default`).
- Teclado virtual de dos octavas y media docena de detalles: teclas blancas y
  negras, notas, tecla asignada y animación de las cuerdas al tocar.
- Sonido con clic de mouse sobre el teclado o con el teclado físico.
- **Asignación de teclas configurable** en un diálogo: clic en la nota,
  presionar la tecla deseada, guardar. Se pueden dejar notas sin asignar
  (Retroceso) y restaurar los valores por defecto.
- Detección de teclas duplicadas.
- Volumen ajustable y persistente.
- Configuración guardada en `~/.config/violin-virtual/violin.conf`.

  ![img1](/src/img2.png)

## Dependencias

En Debian/Ubuntu/Linux Mint:

```bash
sudo apt install build-essential libgtk-3-dev libasound2-dev pkg-config
```

## Compilar y ejecutar

```bash
cd violin-virtual
make
./violin        # o: make run
```

Instalación opcional:

```bash
sudo make install          # copia el binario a /usr/local/bin
```

## Uso

- Hacé clic en la ventana o usá el teclado físico.
- **Configurar teclas** (barra superior): abre el diálogo de asignación.
  - Clic en el casillero de una nota y presioná la nueva tecla.
  - Retroceso o Supr borra la asignación.
  - «Restablecer» vuelve a la distribución por defecto.
  - «Guardar» aplica y escribe el archivo de configuración.
- El control de volumen de la barra inferior se guarda al cerrar.

### Distribución por defecto

La octava baja (C4–B4) usa la fila inferior y la octava alta (C5–C6) la fila
superior, con las teclas negras en la fila intermedia, como un piano:

| Nota | Tecla | Nota | Tecla |
|------|-------|------|-------|
| C4   | Z     | C5   | Q     |
| C#4  | S     | C#5  | 2     |
| D4   | X     | D5   | W     |
| D#4  | D     | D#5  | 3     |
| E4   | C     | E5   | E     |
| F4   | V     | F5   | R     |
| F#4  | G     | F#5  | 5     |
| G4   | B     | G5   | T     |
| G#4  | H     | G#5  | 6     |
| A4   | N     | A5   | Y     |
| A#4  | J     | A#5  | 7     |
| B4   | M     | B5   | U     |
|      |       | C6   | I     |

## Archivo de configuración

Se crea automáticamente en la primera ejecución:

```ini
[general]
volumen=0.8

[teclas]
C4=z
C#4=s
D4=x
...
C6=i
```

Cada valor es el nombre GDK de la tecla (por ejemplo `a`, `space`, `comma`,
`Up`, `F1`). Si se edita a mano, alcanza con reiniciar la aplicación. Una
entrada vacía (`C4=`) deja la nota sin tecla, aunque siempre se puede tocar
con el mouse.

## Estructura del proyecto

```
violin-virtual/
├── Makefile
├── README.md
└── src/
    ├── main.c      # Ventana, dibujo Cairo, eventos y diálogo de teclas
    ├── audio.c/h   # Motor de audio (hilo ALSA y síntesis)
    └── config.c/h  # Persistencia con GKeyFile
```

## Problemas de audio

- Si aparece «Audio no disponible», verificá que PulseAudio/PipeWire esté
  corriendo y que el dispositivo `default` de ALSA exista (`aplay -L`).
- Para probar rápido sin tarjeta de sonido: `ALSA_PCM_CARD=null ./violin`
  (el sonido no se escuchará, pero la interfaz funciona).
- La latencia se configura en `audio.c` (`snd_pcm_set_params`, 40 ms).
