
//LIBRERÍAS
//librerias del sistema operativo
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
// librerias para el ADC en modo oneshot
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
//liberias para los pines de control
#include "driver/gpio.h"
#include "driver/ledc.h"
// librerias para usar los bits
#include <stdio.h>

//DISPLAY 7 SEGMENTOS
// asignar los pines para el display
#define SEG_A 13
#define SEG_B 18
#define SEG_C 14
#define SEG_D 27
#define SEG_E 26
#define SEG_F 25
#define SEG_G 33
// pines que habilitan cada digito
#define COM1 19
#define COM2 21
#define COM3 22
// logica para el display de anodo comun 
const int digitos[10][7] = {
    {0,0,0,0,0,0,1},
    {1,0,0,1,1,1,1},
    {0,0,1,0,0,1,0},
    {0,0,0,0,1,1,0},
    {1,0,0,1,1,0,0},
    {0,1,0,0,1,0,0},
    {0,1,0,0,0,0,0},
    {0,0,0,1,1,1,1},
    {0,0,0,0,0,0,0},
    {0,0,0,0,1,0,0},
};

//ADC
#define POT_CANAL    ADC_CHANNEL_6 // potenciometro conectado al gpio34
#define ADC_MUESTRAS 10 // promedio de muestras para disminuir ruido

adc_oneshot_unit_handle_t adc1_handle;
adc_cali_handle_t         adc_cali_handle;

// BOTONES Y LEDS
// botones usandos en pull-up
// presionado 0 y suelto 1
#define BTN_DER 4
#define BTN_IZQ 5
// leds que indican la direccion
#define LED_VERDE 15
#define LED_ROJO  2
// PUENTE H
#define MOTOR_S1 32   // P-MOS high izquierda (PWM)
#define MOTOR_S2 23   // P-MOS high derecha  (PWM)
#define MOTOR_S3 16   // N-MOS low derecha   (ON)
#define MOTOR_S4 17   // N-MOS low izquierda (ON)
// configuracion de la  PWM
#define PWM_FRECUENCIA  1000
#define PWM_RESOLUCION  LEDC_TIMER_12_BIT
#define PWM_MAX         4095
// 2 canales de pwm uno para cada MOSFET
#define PWM_CANAL_S1 LEDC_CHANNEL_0
#define PWM_CANAL_S2 LEDC_CHANNEL_1
#define TIEMPO_FRENO_MS 200
#define RAMPA_PASO      60
#define RAMPA_DELAY_MS  10
// VARIABLES
int direccion = 0;           // pedida por los botones
int direccion_actual = 0;    // aplicada
// duty para cambiar de direccion sin golpes mecanicos 
uint32_t duty_actual = 0;  // pwm actual con rampa
// inicializacion del ADC
void adc_init(void) {
    // creamos la unidad del ADC1
    adc_oneshot_new_unit(&(adc_oneshot_unit_init_cfg_t){
        .unit_id = ADC_UNIT_1
    }, &adc1_handle);
    // configuracion del canal del ADC
    adc_oneshot_config_channel(adc1_handle, POT_CANAL,
        &(adc_oneshot_chan_cfg_t){
            .bitwidth = ADC_BITWIDTH_DEFAULT,
            .atten = ADC_ATTEN_DB_12
        });
     // correcion matematico para leer el valor mas real
    adc_cali_create_scheme_line_fitting(
        &(adc_cali_line_fitting_config_t){
            .unit_id = ADC_UNIT_1,
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_DEFAULT
        }, &adc_cali_handle);
}
// leemo el potenciometro
int leer_adc_raw(void) {
    int raw, suma = 0;
    for (int i=0;i<ADC_MUESTRAS;i++) {
        adc_oneshot_read(adc1_handle, POT_CANAL, &raw);
        suma += raw;
    }
    return suma / ADC_MUESTRAS;
}
// convierte a un rango de 0-100 el valor de porcentaje 
int raw_a_porcentaje(int raw) {
    int p = (raw * 100) / 4095;
    if (p < 0) p = 0;
    if (p > 100) p = 100;
    return p;
}

// inicializamos el DISPLAY
// todos los pines como salida
void display_init(void) {
    int pines[] = {SEG_A,SEG_B,SEG_C,SEG_D,SEG_E,SEG_F,SEG_G,COM1,COM2,COM3};
    for(int i=0;i<10;i++){
        gpio_config(&(gpio_config_t){
            .pin_bit_mask = 1ULL<<pines[i],
            .mode = GPIO_MODE_OUTPUT
        });
        gpio_set_level(pines[i], 1);
    }
}
// multiplexion de los digitos 
void mostrar_numero(int n) {
    int c=n/100, d=(n/10)%10, u=n%10;
    gpio_set_level(COM1,0); for(int i=0;i<7;i++) gpio_set_level(SEG_A+i,digitos[c][i]); vTaskDelay(5);
    gpio_set_level(COM1,1);
    gpio_set_level(COM2,0); for(int i=0;i<7;i++) gpio_set_level(SEG_A+i,digitos[d][i]); vTaskDelay(5);
    gpio_set_level(COM2,1);
    gpio_set_level(COM3,0); for(int i=0;i<7;i++) gpio_set_level(SEG_A+i,digitos[u][i]); vTaskDelay(5);
    gpio_set_level(COM3,1);
}

// botones con pull-up interno y leds como salida 
void botones_leds_init(void) {
    gpio_config(&(gpio_config_t){
        .pin_bit_mask = (1ULL<<LED_VERDE)|(1ULL<<LED_ROJO),
        .mode = GPIO_MODE_OUTPUT
    });
    gpio_config(&(gpio_config_t){
        .pin_bit_mask = (1ULL<<BTN_DER)|(1ULL<<BTN_IZQ),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE
    });
}
// configuramos la direccion de los leds
void leer_botones(void) {
    if (!gpio_get_level(BTN_DER)) direccion = 0;
    if (!gpio_get_level(BTN_IZQ)) direccion = 1;
}
// direccion real de los leds 
void actualizar_leds(void) {
    gpio_set_level(LED_VERDE, direccion_actual==0);
    gpio_set_level(LED_ROJO,  direccion_actual==1);
}


// inicializamos el motor 
void motor_init(void) {
    // configuramos el temporizador de la pwm 
    ledc_timer_config(&(ledc_timer_config_t){
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = PWM_FRECUENCIA,
        .duty_resolution = PWM_RESOLUCION
    });

    ledc_channel_config(&(ledc_channel_config_t){
        .gpio_num = MOTOR_S1,
        .channel = PWM_CANAL_S1,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0
    });

    ledc_channel_config(&(ledc_channel_config_t){
        .gpio_num = MOTOR_S2,
        .channel = PWM_CANAL_S2,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0
    });
    // mosfet como gpio simples
    gpio_config(&(gpio_config_t){
        .pin_bit_mask = (1ULL<<MOTOR_S3)|(1ULL<<MOTOR_S4),
        .mode = GPIO_MODE_OUTPUT
    });
}
// funcion para que el puente H funcione
void aplicar_puente(uint32_t duty, int dir) {
    if (dir==0) { // DERECHA
        // entre pwm en un solo transistor
        //+12V luego S1 con pwm, luego el motor, y luego S4 que va al GND
        ledc_set_duty(LEDC_LOW_SPEED_MODE,PWM_CANAL_S1,duty);
        ledc_set_duty(LEDC_LOW_SPEED_MODE,PWM_CANAL_S2,0);
        gpio_set_level(MOTOR_S4, duty>0);
        gpio_set_level(MOTOR_S3, 0);
    } else {      // IZQUIERDA
        //+12V --> S2 que va al PWM, luego al motor, y luego al S3 que va al GND
        ledc_set_duty(LEDC_LOW_SPEED_MODE,PWM_CANAL_S1,0);
        ledc_set_duty(LEDC_LOW_SPEED_MODE,PWM_CANAL_S2,duty);
        gpio_set_level(MOTOR_S3, duty>0);
        gpio_set_level(MOTOR_S4, 0);
    }
 
    ledc_update_duty(LEDC_LOW_SPEED_MODE,PWM_CANAL_S1);
    ledc_update_duty(LEDC_LOW_SPEED_MODE,PWM_CANAL_S2);
}
// controlamos el motor con rampa 
void motor_set(int porcentaje, int dir) {
    uint32_t objetivo = (porcentaje * PWM_MAX) / 100;

    if (dir != direccion_actual) {
        while (duty_actual > 0) {
            duty_actual = duty_actual > RAMPA_PASO ? duty_actual - RAMPA_PASO : 0;
            aplicar_puente(duty_actual, direccion_actual);
            vTaskDelay(pdMS_TO_TICKS(RAMPA_DELAY_MS));
        }
        aplicar_puente(0, direccion_actual);
        vTaskDelay(pdMS_TO_TICKS(TIEMPO_FRENO_MS));
        direccion_actual = dir;
    }

    if (duty_actual < objetivo) duty_actual += RAMPA_PASO;
    if (duty_actual > objetivo) duty_actual -= RAMPA_PASO;
    if (duty_actual > objetivo && duty_actual < objetivo+RAMPA_PASO) duty_actual = objetivo;

    aplicar_puente(duty_actual, direccion_actual);
}

// MAIN
void app_main(void) {
    adc_init();
    display_init();
    botones_leds_init();
    motor_init();

    while (1) {
        leer_botones();
        int raw = leer_adc_raw();
        int porcentaje = raw_a_porcentaje(raw);

        motor_set(porcentaje, direccion);
        actualizar_leds();

        for(int i=0;i<15;i++){
            mostrar_numero(porcentaje);
            leer_botones();
        }
    }
}