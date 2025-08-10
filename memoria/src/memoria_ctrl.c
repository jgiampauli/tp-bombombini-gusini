#include "memoria_ctrl.h"

static t_bitarray* memoria_bitarray;
static pthread_mutex_t MUTEX_MEM_BITARRAY;
static char* bitarray = NULL;


void iniciar_memoria_bitarray(int tamanio, int tamanio_frame){
    pthread_mutex_init(&MUTEX_MEM_BITARRAY, 0);
    int total_frames = (tamanio / tamanio_frame);
    int total_frames_en_bytes = ceil((double) total_frames /8.0);
    bitarray = calloc(total_frames_en_bytes, sizeof(char));
    memoria_bitarray = bitarray_create_with_mode(bitarray, total_frames_en_bytes, LSB_FIRST);
}

void eliminar_memoria_bitarray(void) {
    bitarray_destroy(memoria_bitarray);
    pthread_mutex_destroy(&MUTEX_MEM_BITARRAY);
    free(bitarray);
    log_info(logger, "Bitarray de control de memoria destruido correctamente");
}

uint32_t espacio_disponible () {
    uint32_t espacio_libre = 0;
    pthread_mutex_lock(&MUTEX_MEM_BITARRAY);
    for (int i = 0; i < bitarray_get_max_bit(memoria_bitarray); i++)
    {
        if(bitarray_test_bit(memoria_bitarray, i) == 0) {
            espacio_libre ++;
        }
    }
    pthread_mutex_unlock(&MUTEX_MEM_BITARRAY);
    
    return espacio_libre*cfg.tam_pagina;
}

int asignar_marco_libre() {
    pthread_mutex_lock(&MUTEX_MEM_BITARRAY);
    for (int i = 0; i < bitarray_get_max_bit(memoria_bitarray); i++)
    {
        if (bitarray_test_bit(memoria_bitarray, i) == 0)
        {
            bitarray_set_bit(memoria_bitarray, i);
            pthread_mutex_unlock(&MUTEX_MEM_BITARRAY);
            return i;
        }
    }
    pthread_mutex_unlock(&MUTEX_MEM_BITARRAY);
    return -1;
}

void marcar_frame_libre(uint32_t frame){
    pthread_mutex_lock(&MUTEX_MEM_BITARRAY);
    bitarray_clean_bit(memoria_bitarray, frame);
    pthread_mutex_unlock(&MUTEX_MEM_BITARRAY);
}

int frames_disponibles(){
    pthread_mutex_lock(&MUTEX_MEM_BITARRAY);
    int contador = 0;
    int max_bit = bitarray_get_max_bit(memoria_bitarray);
    for (int i = 0; i < max_bit; i++) {
        if (!bitarray_test_bit(memoria_bitarray, i)) {
            contador++;
        }
    }
    pthread_mutex_unlock(&MUTEX_MEM_BITARRAY);
    return contador;
}