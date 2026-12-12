# A1T4 — Animación en tira LED WS2812B con FreeRTOS

Práctica **A1T4 "Práctica ambientes de programación usando un RTOS"** de la materia
**Teoría y Práctica del IoT de Sistemas Embebidos (09S)**.

Programa en C++ desarrollado en **Visual Studio Code + PlatformIO** para la tarjeta
**STM32F103C8 "Blue Pill"** con el framework **STM32duino**. Utiliza **FreeRTOS**
(librería *STM32duino FreeRTOS*) para animar una **tira LED WS2812B de 30 LEDs**
(librería *FastLED*) con un arcoíris RGB que se desplaza continuamente.

> Nota sobre la librería de la tira: el texto de la actividad la menciona como
> "freeLED". En el registro de PlatformIO no existe una librería con ese nombre
> para tiras WS2812; la librería estándar y equivalente es **FastLED**
> (`fastled/FastLED`), que es la que usa este proyecto.

**Autor:** Damian Alejandro Perez Buenrostro — 22480898
**Fecha:** 11 de diciembre de 2026

## Arquitectura FreeRTOS

| Tarea | Prioridad | Periodo | Función |
|---|---|---|---|
| `TareaTira` | 3 (alta) | 20 ms | Copia el frame del buffer compartido y lo envía a la tira con `FastLED.show()`. Es la de mayor prioridad porque el envío tiene el requisito de tiempo más estricto. |
| `TareaAnimacion` | 2 (media) | 20 ms | Genera el siguiente frame del arcoíris (matiz HSV que avanza) en el buffer compartido. |
| `TareaEstado` | 1 (baja) | 1 s | Parpadea el LED integrado PC13 y reporta uptime, frames enviados y matiz por el puerto serie. |

Un **mutex** (`g_mutexFrame`) protege el buffer de frame compartido entre
`TareaAnimacion` (escribe) y `TareaTira` (lee), para que nunca se envíe un
frame a medio actualizar. El envío a la tira se hace **fuera** del mutex para
no bloquear a la tarea de animación durante los ~0.9 ms que tarda la
transmisión de los 30 LEDs.

## Conexiones

| Tira WS2812B | Blue Pill |
|---|---|
| DIN (datos) | **PA0** |
| 5V | **5V** |
| GND | **GND** (tierra común) |

- LED de estado: **PC13** (LED integrado de la Blue Pill, activo en bajo).
- Puerto serie: USART1, **PA9 (TX) / PA10 (RX)**, 115200 baudios.
- Brillo limitado a 96/255 en el código para no exigir demasiada corriente
  si la tira se alimenta por USB.

## Cómo compilar y subir

Requisitos: Visual Studio Code con la extensión **PlatformIO IDE** instalada.

1. Abrir esta carpeta en VS Code (`Archivo → Abrir carpeta`).
2. PlatformIO descarga solo la plataforma `ststm32`, el toolchain y las
   librerías declaradas en `platformio.ini` (`STM32duino FreeRTOS` y `FastLED`).
3. Compilar con el botón **✓ Build** de la barra de PlatformIO, o por terminal:

   ```bash
   pio run
   ```

4. Conectar la Blue Pill (ST-Link o bootloader serie, según la tarjeta) y subir:

   ```bash
   pio run -t upload
   ```

5. Abrir el monitor serie a 115200 baudios:

   ```bash
   pio device monitor
   ```

   Debe verse el arranque y, cada segundo, una línea de estado como:

   ```
   [Estado] Uptime: 5 s | Frames enviados: 250 | Matiz base: 244
   ```

## Estructura del proyecto

```
proyecto/
├── platformio.ini      Configuración: board bluepill_f103c8, framework
│                       STM32duino y librerías (FreeRTOS + FastLED)
├── src/
│   └── main.cpp        Programa completo, comentado en español
├── README.md           Este archivo
└── .gitignore          Excluye .pio/ y binarios del repositorio
```

## Repositorio Git

El proyecto está publicado en GitHub:

**URL del repositorio: https://github.com/Damianss24/a1t4-tira-ws2812b**

Para clonarlo:

```bash
git clone https://github.com/Damianss24/a1t4-tira-ws2812b.git
```
