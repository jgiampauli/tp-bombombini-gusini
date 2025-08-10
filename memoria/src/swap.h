#ifndef SWAP_H_
#define SWAP_H_

#include <stdint.h>
#include "unistd.h"
#include <commons/string.h>
#include "string.h"
#include "sys/mman.h"
#include "stdlib.h"
#include <stdio.h>
#include "memoria_config.h"
#include <pthread.h>
#include "commons/collections/list.h"
#include "memoria_wri.h"
#include "paginacion.h"

typedef struct {
    bool esta_en_swap;
    uint32_t pid;
    uint32_t posicion_swap;
    t_pagina* pagina_a_suspender;
}t_entrada_swap;

typedef struct {
    int fd_swap;
    void* map_swap;
    uint32_t tamanio_archivo;
    t_bitarray* bitmap_swap;
}t_swap_manager;

int iniciar_swap(char*, uint32_t);
void iniciar_bitmap_swap(t_swap_manager*);
int agregar_entrada_a_swap(uint32_t, uint32_t, t_pagina*);
uint32_t cantidad_entradas_en_suspendido(uint32_t);
int desuspendiendo_contenido(uint32_t frames_necesarios ,uint32_t pid, void** entradas, t_tabla_pagina* tabla);
void ocupar_frame_swap(uint32_t);
int posicion_disponible_swap();
void liberar_swap(void);

#endif