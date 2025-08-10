#ifndef PROCESOS_H_
#define PROCESOS_H_

#include "commons/collections/list.h"
#include <commons/collections/dictionary.h>
#include <stdlib.h>
#include <unistd.h>
#include "../../utils/include/utils.h"
#include "../../utils/include/utilsHandshake.h"
#include "utils.h"
#include <stdio.h>
#include <string.h>
#include "memoria_config.h"
#include "memoria_ctrl.h"
#include "memoria_verif_dispo.h"
#include "paginacion.h"
#include <pthread.h>
#include "swap.h"

typedef struct {
    char* archivo;
    t_list* instrucciones;
    t_dictionary* metricas;
    uint32_t pid;
    uint32_t tam_proceso;
    t_tabla_pagina* tabla_paginas;
} t_proceso_mem;

void iniciar_lista_procesos();
int iniciar_proceso_en_memoria(t_buffer*);
t_proceso_mem* proceso_mem_create(void);
void cargar_instrucciones_proceso(t_proceso_mem* proceso);
t_proceso_mem* buscar_proceso_por_pid_mem(uint32_t );
void deserializar_instruccion(t_buffer* payload,uint32_t* pid, uint32_t* pc);
char* obtener_instruccion(uint32_t pid, uint32_t pc);
void proceso_destroyer(void* proceso);
t_tabla_pagina* tabla_principal_de_pid(int pid);

int suspender_proceso(t_proceso_mem*);
void recorrer_tabla_a_suspender(uint32_t pid,t_tabla_pagina* tabla, uint32_t nivel, int* susp);
int desuspender_proceso(t_proceso_mem*);

void iniciar_metricas(t_proceso_mem*);
void aumentar_metrica(t_dictionary* dictionary, char* key);
void mostrar_metricas(uint32_t, t_dictionary*);
void eliminar_metricas(t_dictionary*);
void destruir_lista_instrucciones(void*);
void remover_proceso_de_lista_procesos(uint32_t );
void eliminar_lista_procesos(void);
#endif