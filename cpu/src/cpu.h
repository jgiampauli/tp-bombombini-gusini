#ifndef CPU_H
#define CPU_H

#include <commons/log.h>
#include <commons/config.h>
#include "cpuKernel.h"
#include "cpuIO.h"
#include "cpu_mmu.h"
#include "tlb.h"
#include "cache_paginas.h"


extern t_log* logger_cpu;
extern t_config* config_cpu;
extern int conexion_memoria;
extern int conexion_kernel_dispatch;
extern int conexion_kernel_interrupt;
extern char* cpu_id;
extern t_mem_config_msg* config_msj;
typedef enum {
    CLOCK,
    CLOCK_M
} algoritmo_cache;

typedef enum {
    FIFO,
    LRU
} algoritmo_tlb;

typedef struct {
    char* ip_memoria;
    char* puerto_memoria;
    char* ip_kernel;
    char* puerto_kernel_dispatch;
    char* puerto_kernel_interrupt;
    int entradas_tlb;
    algoritmo_tlb reemplazo_tlb;
    int entradas_cache;
    algoritmo_cache reemplazo_cache;
    int retardo_cache;
} ConfigCPU;



extern ConfigCPU config_cpu_data;

void tlb_init(int entradas, algoritmo_tlb algoritmo);
void cache_init(uint32_t entradas_max, algoritmo_cache algoritmo, int entradas_max_tlb);
void* hilo_escucha_kernel_cpu(void* arg);
void cerrar_todo();
void cargar_config();
void* hilo_escucha_interrupt(void* );
void recibir_protocolo_memoria(int socket, u_int32_t* tam_pagina, u_int32_t* niveles_tabla, u_int32_t* entradas_tabla);

#endif


