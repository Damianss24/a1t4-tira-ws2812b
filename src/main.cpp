/*
 * ============================================================================
 *  A1T4 - Practica ambientes de programacion usando un RTOS
 * ============================================================================
 *  Programa en C++ con FreeRTOS (STM32duino) que anima una tira LED
 *  WS2812B de 30 LEDs con un arcoiris RGB que se desplaza continuamente.
 *
 *  Tarjeta : STM32F103C8 "Blue Pill"
 *  Entorno : Visual Studio Code + PlatformIO (framework STM32duino)
 *  Librerias: STM32duino FreeRTOS y FastLED
 *
 *  Conexiones:
 *    Tira WS2812B  DIN  -> PA0   (datos, protocolo de un solo hilo)
 *    Tira WS2812B  5V   -> 5V    (alimentacion de la tira)
 *    Tira WS2812B  GND  -> GND   (tierra comun con la tarjeta)
 *    LED de estado      -> PC13  (LED integrado de la Blue Pill, activo en bajo)
 *    Puerto serie       -> USART1, PA9 (TX) / PA10 (RX), 115200 baudios
 *
 *  Arquitectura FreeRTOS (tres tareas y un mutex):
 *    TareaTira      (prioridad 3, alta)  : cada 20 ms copia el frame del
 *                                           buffer compartido y lo envia a
 *                                           la tira con FastLED.show().
 *    TareaAnimacion (prioridad 2, media) : cada 20 ms genera el siguiente
 *                                           frame del arcoiris en el buffer.
 *    TareaEstado    (prioridad 1, baja)  : parpadea el LED PC13 y reporta
 *                                           el estado por el puerto serie.
 *    Mutex g_mutexFrame protege el buffer compartido para que la tarea que
 *    escribe y la que lee nunca lo dejen a medio actualizar.
 *
 *  Autor : Damian Alejandro Perez Buenrostro (22480898)
 *  Materia: Teoria y Practica del IoT de Sistemas Embebidos (09S)
 *  Fecha : 11 de diciembre de 2026
 * ============================================================================
 */

#include <Arduino.h>
#include <STM32FreeRTOS.h>   // FreeRTOS para STM32duino
#include <FastLED.h>         // Control de la tira WS2812B

// ----------------------------------------------------------------------------
// Configuracion de la tira LED
// ----------------------------------------------------------------------------
#define NUM_LEDS        30        // La tira tiene 30 LEDs
#define PIN_TIRA        PA0       // Pin de datos (DIN) de la tira
#define PIN_TIRA_FASTLED PA0      // FastLED 3.7.8 reconoce el pin por su
                                  // nombre STM32duino (PA0) en la Blue Pill
#define PIN_LED_ESTADO  PC13      // LED integrado de la Blue Pill
#define BRILLO          96        // Brillo maximo (0-255); se limita para
                                  // no exigir demasiada corriente al USB
#define DELTA_MATIZ     8         // Separacion de matiz entre LEDs vecinos:
                                  // 30 LEDs x 8 = 240, casi toda la rueda
                                  // de color visible a la vez en la tira
#define PERIODO_FRAME_MS 20       // 20 ms por frame = 50 cuadros por segundo

// Arreglo que FastLED envia a la tira y buffer compartido entre tareas.
// La TareaAnimacion escribe en g_bufferFrame y la TareaTira lo copia a
// g_leds; asi el envio a la tira nunca lee un frame a medio generar.
static CRGB g_leds[NUM_LEDS];
static CRGB g_bufferFrame[NUM_LEDS];

// Mutex que protege g_bufferFrame (recurso compartido entre dos tareas)
static SemaphoreHandle_t g_mutexFrame = nullptr;

// Datos de estado que la TareaEstado reporta por el puerto serie.
// Se declaran volatile porque los escriben unas tareas y los lee otra.
static volatile uint32_t g_framesEnviados = 0;
static volatile uint8_t  g_matizActual = 0;

// ----------------------------------------------------------------------------
// TareaAnimacion (prioridad media)
// Genera el frame del arcoiris: cada LED toma un matiz distinto de la rueda
// de color HSV y el matiz base avanza 1 paso por frame, de modo que el
// arcoiris parece desplazarse a lo largo de la tira.
// ----------------------------------------------------------------------------
static void TareaAnimacion(void *parametros)
{
    (void)parametros;
    uint8_t matizBase = 0;

    for (;;)
    {
        // Se toma el mutex antes de tocar el buffer compartido. Si la
        // TareaTira lo esta copiando en ese momento, esta tarea espera
        // bloqueada sin consumir CPU hasta que el mutex quede libre.
        if (xSemaphoreTake(g_mutexFrame, portMAX_DELAY) == pdTRUE)
        {
            for (int i = 0; i < NUM_LEDS; i++)
            {
                // CHSV(matiz, saturacion, valor): color puro y brillante.
                // El matiz de cada LED se desplaza DELTA_MATIZ respecto
                // al anterior para formar el degradado del arcoiris.
                g_bufferFrame[i] = CHSV(matizBase + (i * DELTA_MATIZ), 255, 255);
            }
            g_matizActual = matizBase;
            xSemaphoreGive(g_mutexFrame);   // Se libera el mutex
        }

        matizBase++;   // Avanza la rueda de color (da la vuelta en 255 -> 0)

        // Espera periodica de 20 ms. vTaskDelay bloquea la tarea y cede el
        // procesador a las demas; no es una espera activa como delay().
        vTaskDelay(pdMS_TO_TICKS(PERIODO_FRAME_MS));
    }
}

// ----------------------------------------------------------------------------
// TareaTira (prioridad alta)
// Es la tarea con mayor prioridad porque el envio del frame a la tira es
// la actividad con requisito de tiempo mas estricto: si se retrasa, la
// animacion se ve entrecortada. Copia el buffer bajo mutex y despues envia
// fuera del mutex, para no bloquear a la TareaAnimacion durante el envio
// (30 LEDs tardan aprox. 0.9 ms en transmitirse).
// ----------------------------------------------------------------------------
static void TareaTira(void *parametros)
{
    (void)parametros;
    TickType_t ultimoDespertar = xTaskGetTickCount();

    for (;;)
    {
        if (xSemaphoreTake(g_mutexFrame, portMAX_DELAY) == pdTRUE)
        {
            memcpy(g_leds, g_bufferFrame, sizeof(g_leds));
            xSemaphoreGive(g_mutexFrame);
        }

        // Envia el frame a la tira por el pin PA0. FastLED genera la senal
        // temporizada del WS2812B (800 kHz, un solo hilo de datos).
        FastLED.show();
        g_framesEnviados++;

        // vTaskDelayUntil mantiene un periodo exacto de 20 ms contando
        // desde el despertar anterior, sin acumular deriva aunque el
        // envio tarde un poco.
        vTaskDelayUntil(&ultimoDespertar, pdMS_TO_TICKS(PERIODO_FRAME_MS));
    }
}

// ----------------------------------------------------------------------------
// TareaEstado (prioridad baja)
// Trabajo de fondo sin requisito de tiempo: parpadea el LED integrado PC13
// como senal de "estoy vivo" y cada segundo reporta por el puerto serie el
// tiempo de operacion, los frames enviados y el matiz actual. Al ser la
// de menor prioridad, nunca retrasa a las tareas de la animacion.
// ----------------------------------------------------------------------------
static void TareaEstado(void *parametros)
{
    (void)parametros;
    pinMode(PIN_LED_ESTADO, OUTPUT);

    for (;;)
    {
        // El LED de la Blue Pill esta conectado a 3.3 V, por lo que
        // enciende con nivel bajo (LOW) y apaga con nivel alto (HIGH).
        digitalWrite(PIN_LED_ESTADO, LOW);
        vTaskDelay(pdMS_TO_TICKS(100));
        digitalWrite(PIN_LED_ESTADO, HIGH);
        vTaskDelay(pdMS_TO_TICKS(900));

        Serial.print("[Estado] Uptime: ");
        Serial.print(millis() / 1000);
        Serial.print(" s | Frames enviados: ");
        Serial.print(g_framesEnviados);
        Serial.print(" | Matiz base: ");
        Serial.println(g_matizActual);
    }
}

// ----------------------------------------------------------------------------
// setup(): se ejecuta una sola vez al arrancar. Inicializa el puerto serie
// y la tira, crea el mutex y las tres tareas, y arranca el planificador
// (scheduler) de FreeRTOS. A partir de ese momento el control lo tienen
// las tareas segun su prioridad.
// ----------------------------------------------------------------------------
void setup()
{
    Serial.begin(115200);
    Serial.println();
    Serial.println("A1T4 - Tira WS2812B con FreeRTOS (STM32duino)");
    Serial.println("Creando tareas...");

    // Registro de la tira en FastLED: tipo WS2812B, pin PA0, orden de
    // color GRB (el orden interno de los WS2812B) y correccion de color.
    pinMode(PIN_TIRA, OUTPUT);   // PA0 como salida digital
    FastLED.addLeds<WS2812B, PIN_TIRA_FASTLED, GRB>(g_leds, NUM_LEDS)
        .setCorrection(TypicalLEDStrip);
    FastLED.setBrightness(BRILLO);
    FastLED.clear();
    FastLED.show();   // Arranca con la tira apagada

    // Mutex del buffer compartido. Debe existir antes de crear las tareas
    // que lo usan.
    g_mutexFrame = xSemaphoreCreateMutex();

    // Creacion de tareas: funcion, nombre, tamano de pila (en palabras),
    // parametros, prioridad y handle (no se necesita guardar).
    // Prioridades: en STM32duino FreeRTOS configMAX_PRIORITIES vale 5,
    // asi que las prioridades validas van de 0 (menor) a 4 (mayor).
    xTaskCreate(TareaTira,      "Tira",      256, nullptr, 3, nullptr);
    xTaskCreate(TareaAnimacion, "Animacion", 256, nullptr, 2, nullptr);
    xTaskCreate(TareaEstado,    "Estado",    256, nullptr, 1, nullptr);

    Serial.println("Arrancando el planificador de FreeRTOS...");

    // Arranca el planificador: esta funcion no regresa. Desde aqui el
    // procesador siempre ejecuta la tarea lista de mayor prioridad.
    vTaskStartScheduler();

    // Solo se llega aqui si no hubo memoria suficiente para crear las
    // tareas; en ese caso se detiene el programa.
    for (;;)
    {
    }
}

// loop() queda vacio: en un programa con FreeRTOS el trabajo lo hacen las
// tareas, no el ciclo principal de Arduino. Nunca se ejecuta porque
// vTaskStartScheduler() no regresa.
void loop()
{
}
