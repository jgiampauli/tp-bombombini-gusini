#ifndef CACHE_PAGINAS_H
#define CACHE_PAGINAS_H

#include <stdint.h>
#include <stdbool.h>
#include "cpu.h"
#include "ciclo.h"

typedef struct {
    uint32_t pid;         
    uint32_t pagina;
    uint32_t dir_log;    
    char*    contenido;   
    bool     bit_uso;     
    bool     bit_modificado; 
} entrada_cache;

void cache_destroy(void);
bool cache_leer(uint32_t pid, uint32_t pagina, char** contenido_out);
void cache_cargar(uint32_t pid, uint32_t pagina, const char* contenido, uint32_t direc_log);
void cache_flush_pid(uint32_t pid);
void cache_flush_all(void);
bool cache_habilitada();
void escribir_a_memoria(uint32_t pid, uint32_t pagina, const char* contenido,uint32_t d_log);
void cache_cargar_lectura(uint32_t pid, uint32_t pagina, const char* contenido, uint32_t direc_log);

#endif 

