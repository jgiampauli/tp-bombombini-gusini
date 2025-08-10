#include "cache_paginas.h"
#include <commons/collections/list.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static t_list* cache = NULL;
static uint32_t max_entradas = 0;
static int max_entradas_tlb = 0;
static algoritmo_cache politica;
static uint32_t puntero_reemplazo = 0;
static pthread_mutex_t mutex_cache;

void cache_init(uint32_t entradas_max, algoritmo_cache alg, int entradas_max_tlb) {
    cache = list_create();
    max_entradas_tlb=entradas_max_tlb;
    max_entradas = entradas_max;
    politica = alg;
    puntero_reemplazo = 0;
    pthread_mutex_init(&mutex_cache, NULL);
}

void cache_destroy(void) {
    cache_flush_all();
    list_destroy_and_destroy_elements(cache, free);
    pthread_mutex_destroy(&mutex_cache);
}

bool cache_leer(uint32_t pid, uint32_t pagina, char** contenido_out) {
    pthread_mutex_lock(&mutex_cache);
    for (int i = 0; i < list_size(cache); i++) {
        entrada_cache* e = list_get(cache, i);
        if (e->pid == pid && e->pagina == pagina) {
            e->bit_uso = true;
            *contenido_out = strdup(e->contenido);
            // log_info(logger_cpu, "PID: %u - Cache Hit - Pagina: %u", pid, pagina);

            pthread_mutex_unlock(&mutex_cache);
            return true;
        }
    }

    // log_info(logger_cpu, "PID: %u - Cache Miss - Pagina: %u", pid, pagina);

    pthread_mutex_unlock(&mutex_cache);
    return false;
}

/*void log_estado_cache() {
    log_info(logger_cpu, "--------- ESTADO ACTUAL CACHE ---------");
    for (int i = 0; i < list_size(cache); i++) {
        entrada_cache* e = list_get(cache, i);
        log_info(logger_cpu, "Idx=%d | PID=%u | Página=%u | Uso=%d | Modif=%d",
                 i, e->pid, e->pagina, e->bit_uso, e->bit_modificado);
    }
    log_info(logger_cpu, "---------------------------------------");
}*/

void cache_cargar(uint32_t pid, uint32_t pagina, const char* contenido, uint32_t direc_log) {
    if (max_entradas == 0) return;

    pthread_mutex_lock(&mutex_cache);

    // HIT: ya existe la entrada
    for (int i = 0; i < list_size(cache); i++) {
        entrada_cache* e = list_get(cache, i);
        if (e->pid == pid && e->pagina == pagina) {
            free(e->contenido);
            e->contenido = strdup(contenido);
            e->bit_uso = true;
            e->bit_modificado = true;
            log_info(logger_cpu, "PID: %u - Cache Hit - Pagina: %u", pid, pagina);
            pthread_mutex_unlock(&mutex_cache);
            return;
        }
    }

    // MISS
    log_info(logger_cpu, "PID: %u - Cache Miss - Pagina: %u", pid, pagina);

    // Hay lugar en cache
    if (list_size(cache) < max_entradas) {
        entrada_cache* nueva = malloc(sizeof(entrada_cache));
        nueva->dir_log = direc_log;
        nueva->pid = pid;
        nueva->pagina = pagina;
        nueva->contenido = strdup(contenido);
        nueva->bit_uso = true;
        nueva->bit_modificado = true;
        list_add(cache, nueva);
        log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
        pthread_mutex_unlock(&mutex_cache);
        return;
    }

    // Reemplazo CLOCK/CLOCK-M
    bool reemplazo_hecho = false;

    if (politica == CLOCK) {
        while (!reemplazo_hecho) {
            entrada_cache* candidata = list_get(cache, puntero_reemplazo);
            if (!candidata->bit_uso) {
                if (candidata->bit_modificado) {
                    uint32_t marco = 0;
                    if (!tlb_buscar(candidata->pid, candidata->pagina, &marco)) {
                        if(max_entradas_tlb!=0) { 
                            log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", candidata->pid, candidata->pagina);
                            }
                        uint32_t dir_fisica = mmu_traducir(candidata->dir_log, candidata->pid);
                        marco = dir_fisica / config_msj->tam_pagina;
                        tlb_agregar(candidata->pid, candidata->pagina, marco);
                    } else { 
                        if(max_entradas_tlb!=0) {
                            log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u",candidata->pid, candidata->pagina);
                        }
                    }
                    log_info(logger_cpu, "PID: %u - Memory Update - Página: %u - Frame: %u",
                        candidata->pid, candidata->pagina, marco);
                    escribir_a_memoria(candidata->pid, candidata->pagina, candidata->contenido, candidata->dir_log);
                }
                free(candidata->contenido);
                candidata->dir_log = direc_log;
                candidata->pid = pid;
                candidata->pagina = pagina;
                candidata->contenido = strdup(contenido);
                candidata->bit_uso = true;
                candidata->bit_modificado = true;
                log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                reemplazo_hecho = true;
            } else {
                candidata->bit_uso = false;
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
            }
        }
    }
    
    if (politica == CLOCK_M) {
        int vueltas = 0;
        // 1° pasada: uso=0 y modif=0
        //log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 1");
        //log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        // for (int k = 0; k < list_size(cache); k++) {
        //      entrada_cache* ent = list_get(cache, k);
        //      log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
        //      k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
        //      }
        while (vueltas < max_entradas && !reemplazo_hecho) {
            entrada_cache* candidata = list_get(cache, puntero_reemplazo);
            if (!candidata->bit_uso && !candidata->bit_modificado) {
                free(candidata->contenido);
                candidata->dir_log = direc_log;
                candidata->pid = pid;
                candidata->pagina = pagina;
                candidata->contenido = strdup(contenido);
                candidata->bit_uso = true;
                candidata->bit_modificado = true;
                log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                reemplazo_hecho = true;
            } else {
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                vueltas++;
            }
        }
        // 2° pasada: uso=0 y modif=1
        if (!reemplazo_hecho) {
//log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 2");
                   //log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        // for (int k = 0; k < list_size(cache); k++) {
        //      entrada_cache* ent = list_get(cache, k);
        //      log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
        //      k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
        //      }
            vueltas = 0;
            while (vueltas < max_entradas && !reemplazo_hecho) {
                entrada_cache* candidata = list_get(cache, puntero_reemplazo);
                if (!candidata->bit_uso && candidata->bit_modificado) {
                    uint32_t marco = 0;
                    if (!tlb_buscar(candidata->pid, candidata->pagina, &marco)) {
                        if(max_entradas_tlb!=0) { 
                            log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", candidata->pid, candidata->pagina);
                            }
                        uint32_t dir_fisica = mmu_traducir(candidata->dir_log, candidata->pid);
                        marco = dir_fisica / config_msj->tam_pagina;
                        tlb_agregar(candidata->pid, candidata->pagina, marco);
                    } else { 
                        if(max_entradas_tlb!=0) {
                            log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u",candidata->pid, candidata->pagina);
                        }
                    }
                    log_info(logger_cpu, "PID: %u - Memory Update - Página: %u - Frame: %u",
                        candidata->pid, candidata->pagina, marco);
                    escribir_a_memoria(candidata->pid, candidata->pagina, candidata->contenido, candidata->dir_log);
                    free(candidata->contenido);
                    candidata->dir_log = direc_log;
                    candidata->pid = pid;
                    candidata->pagina = pagina;
                    candidata->contenido = strdup(contenido);
                    candidata->bit_uso = true;
                    candidata->bit_modificado = true;
                    log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    reemplazo_hecho = true;
                } else {
                    if (candidata->bit_uso) candidata->bit_uso = false;
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    vueltas++;
                }
            }
        }
        // 3° pasada: uso=0 y modif=0
        if (!reemplazo_hecho) {
            //log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 3");
            //log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        // for (int k = 0; k < list_size(cache); k++) {
        //      entrada_cache* ent = list_get(cache, k);
        //      log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
        //      k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
        //      }
            vueltas = 0;
        while (vueltas < max_entradas && !reemplazo_hecho) {
            entrada_cache* candidata = list_get(cache, puntero_reemplazo);
            if (!candidata->bit_uso && !candidata->bit_modificado) {
                free(candidata->contenido);
                candidata->dir_log = direc_log;
                candidata->pid = pid;
                candidata->pagina = pagina;
                candidata->contenido = strdup(contenido);
                candidata->bit_uso = true;
                candidata->bit_modificado = true;
                log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                reemplazo_hecho = true;
            } else {
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                vueltas++;
                }
            }
        }
        // 4° pasada: uso=0 y modif=1
        if (!reemplazo_hecho) {
            //log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 4");
                   //log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        // for (int k = 0; k < list_size(cache); k++) {
        //      entrada_cache* ent = list_get(cache, k);
        //      log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
        //      k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
        //      }
            vueltas = 0;
            while (vueltas < max_entradas && !reemplazo_hecho) {
                entrada_cache* candidata = list_get(cache, puntero_reemplazo);
                if (!candidata->bit_uso && candidata->bit_modificado) {
                    uint32_t marco = 0;
                    if (!tlb_buscar(candidata->pid, candidata->pagina, &marco)) {
                        if(max_entradas_tlb!=0) { 
                            log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", candidata->pid, candidata->pagina);
                            }
                        uint32_t dir_fisica = mmu_traducir(candidata->dir_log, candidata->pid);
                        marco = dir_fisica / config_msj->tam_pagina;
                        tlb_agregar(candidata->pid, candidata->pagina, marco);
                    } else { 
                        if(max_entradas_tlb!=0) {
                            log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u",candidata->pid, candidata->pagina);
                        }
                    }
                    log_info(logger_cpu, "PID: %u - Memory Update - Página: %u - Frame: %u",
                        candidata->pid, candidata->pagina, marco);
                    escribir_a_memoria(candidata->pid, candidata->pagina, candidata->contenido, candidata->dir_log);
                    free(candidata->contenido);
                    candidata->dir_log = direc_log;
                    candidata->pid = pid;
                    candidata->pagina = pagina;
                    candidata->contenido = strdup(contenido);
                    candidata->bit_uso = true;
                    candidata->bit_modificado = true;
                    log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    reemplazo_hecho = true;
                } else {
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    vueltas++;
                }
            }
        }
    
    }

    pthread_mutex_unlock(&mutex_cache);
}

void cache_flush_pid(uint32_t pid) {
    pthread_mutex_lock(&mutex_cache);
    for (int i = 0; i < list_size(cache); ) {
        entrada_cache* e = list_get(cache, i);
        if (e->pid == pid) {
            if (e->bit_modificado) {
                escribir_a_memoria(e->pid, e->pagina, e->contenido, e->dir_log);
            }
            list_remove_and_destroy_element(cache, i, free);
        } else {
            i++;
        }
    }
    pthread_mutex_unlock(&mutex_cache);
}

void cache_flush_all(void) {
    pthread_mutex_lock(&mutex_cache);
    for (int i = 0; i < list_size(cache); i++) {
        entrada_cache* e = list_get(cache, i);
        if (e->bit_modificado) {
            escribir_a_memoria(e->pid, e->pagina, e->contenido, e->dir_log);
        }
    }
    list_clean_and_destroy_elements(cache, free);
    pthread_mutex_unlock(&mutex_cache);
}

bool cache_habilitada() {
    return config_cpu_data.entradas_cache > 0;
}

void escribir_a_memoria(uint32_t pid, uint32_t pagina, const char* contenido, uint32_t d_log) {
    uint32_t marco = 0;
    if (tlb_buscar(pid, pagina, &marco)) {
        if(max_entradas_tlb!=0) {
            log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u", pid, pagina);
            }
        
        } else {
            if(max_entradas_tlb!=0) {
                log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", pid, pagina);
                }
            uint32_t dir_fisica_tmp = mmu_traducir(d_log, pid);
            marco = dir_fisica_tmp / config_msj->tam_pagina;
            tlb_agregar(pid, pagina, marco);
        }

    uint32_t dir_fisica = marco * config_msj->tam_pagina + (d_log % config_msj->tam_pagina);
    //log_info(logger_cpu, "Contenido %s", contenido);
    enviar_escritura_a_memoria(pid, dir_fisica, contenido);
    t_paquete* paquete_resp_esc = recibir_paquete(conexion_memoria);
    if(!esperar_ok(paquete_resp_esc, logger_cpu)) {
        log_error(logger_cpu, "Error de escritura en memoria");
    }
    //log_info(logger_cpu, "PID %d - Accion: Escribir - Direccion Fisica: %u valor: %s", pid, dir_fisica, contenido);
}

void cache_cargar_lectura(uint32_t pid, uint32_t pagina, const char* contenido, uint32_t direc_log) {
    if (max_entradas == 0) return;

    pthread_mutex_lock(&mutex_cache);

    // Buscar hit en cache
    for (int i = 0; i < list_size(cache); i++) {
        entrada_cache* e = list_get(cache, i);
        if (e->pid == pid && e->pagina == pagina) {
            e->bit_uso = true;
            log_info(logger_cpu, "PID: %u - Cache Hit - Pagina: %u", pid, pagina);
            pthread_mutex_unlock(&mutex_cache);
            return;
        }
    }

    // Miss
    log_info(logger_cpu, "PID: %u - Cache Miss - Pagina: %u", pid, pagina);

    // Hay lugar: agrego
    if (list_size(cache) < max_entradas) {
        entrada_cache* nueva = malloc(sizeof(entrada_cache));
        nueva->dir_log = direc_log;
        nueva->pid = pid;
        nueva->pagina = pagina;
        nueva->contenido = strdup(contenido);
        nueva->bit_uso = true;
        nueva->bit_modificado = false;
        list_add(cache, nueva);
        log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
        pthread_mutex_unlock(&mutex_cache);
        return;
    }

    // Reemplazo CLOCK/CLOCK-M (solo para lectura, no marcar modificado)
    bool reemplazo_hecho = false;

    if (politica == CLOCK) {
        while (!reemplazo_hecho) {
            entrada_cache* candidata = list_get(cache, puntero_reemplazo);
            if (!candidata->bit_uso) {
                if (candidata->bit_modificado) {
                    uint32_t marco = 0;
                    if (!tlb_buscar(candidata->pid, candidata->pagina, &marco)) {
                        if(max_entradas_tlb!=0) { 
                            log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", candidata->pid, candidata->pagina);
                            }
                        uint32_t dir_fisica = mmu_traducir(candidata->dir_log, candidata->pid);
                        marco = dir_fisica / config_msj->tam_pagina;
                        tlb_agregar(candidata->pid, candidata->pagina, marco);
                    } else { 
                        if(max_entradas_tlb!=0) {
                            log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u",candidata->pid, candidata->pagina);
                        }
                    }
                    log_info(logger_cpu, "PID: %u - Memory Update - Página: %u - Frame: %u",
                        candidata->pid, candidata->pagina, marco);
                    escribir_a_memoria(candidata->pid, candidata->pagina, candidata->contenido, candidata->dir_log);
                }
                free(candidata->contenido);
                candidata->dir_log = direc_log;
                candidata->pid = pid;
                candidata->pagina = pagina;
                candidata->contenido = strdup(contenido);
                candidata->bit_uso = true;
                candidata->bit_modificado = false;
                log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                reemplazo_hecho = true;
            } else {
                candidata->bit_uso = false;
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
            }
        }
    } 
    
    if (politica == CLOCK_M) {
 /*log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 1");
               log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        for (int k = 0; k < list_size(cache); k++) {
             entrada_cache* ent = list_get(cache, k);
             log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
             k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
             }*/
        int vueltas = 0;
        // 1° pasada: uso=0 y modif=0
        while (vueltas < max_entradas && !reemplazo_hecho) {
            entrada_cache* candidata = list_get(cache, puntero_reemplazo);
            if (!candidata->bit_uso && !candidata->bit_modificado) {
                free(candidata->contenido);
                candidata->dir_log = direc_log;
                candidata->pid = pid;
                candidata->pagina = pagina;
                candidata->contenido = strdup(contenido);
                candidata->bit_uso = true;
                candidata->bit_modificado = false;
                log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                reemplazo_hecho = true;
            } else {
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                vueltas++;
            }
        }
        // 2° pasada: uso=0 y modif=1
        if (!reemplazo_hecho) {
            /*log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 2");
                   log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        for (int k = 0; k < list_size(cache); k++) {
             entrada_cache* ent = list_get(cache, k);
             log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
             k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
             }*/
            vueltas = 0;
            while (vueltas < max_entradas && !reemplazo_hecho) {
                entrada_cache* candidata = list_get(cache, puntero_reemplazo);
                if (!candidata->bit_uso && candidata->bit_modificado) {
                    uint32_t marco = 0;
                    if (!tlb_buscar(candidata->pid, candidata->pagina, &marco)) {
                        if(max_entradas_tlb!=0) { 
                            log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", candidata->pid, candidata->pagina);
                            }
                        uint32_t dir_fisica = mmu_traducir(candidata->dir_log, candidata->pid);
                        marco = dir_fisica / config_msj->tam_pagina;
                        tlb_agregar(candidata->pid, candidata->pagina, marco);
                    } else { 
                        if(max_entradas_tlb!=0) {
                            log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u",candidata->pid, candidata->pagina);
                        }
                    }
                    log_info(logger_cpu, "PID: %u - Memory Update - Página: %u - Frame: %u",
                        candidata->pid, candidata->pagina, marco);
                    escribir_a_memoria(candidata->pid, candidata->pagina, candidata->contenido, candidata->dir_log);
                    free(candidata->contenido);
                    candidata->dir_log = direc_log;
                    candidata->pid = pid;
                    candidata->pagina = pagina;
                    candidata->contenido = strdup(contenido);
                    candidata->bit_uso = true;
                    candidata->bit_modificado = false;
                    log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    reemplazo_hecho = true;
                } else {
                    if (candidata->bit_uso) candidata->bit_uso = false;
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    vueltas++;
                }
            }
        }

    // 3° pasada: uso=0 y modif=0
        if (!reemplazo_hecho) {
            /*log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 3");
                   log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        for (int k = 0; k < list_size(cache); k++) {
             entrada_cache* ent = list_get(cache, k);
             log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
             k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
             }*/
            vueltas = 0;
        while (vueltas < max_entradas && !reemplazo_hecho) {
            entrada_cache* candidata = list_get(cache, puntero_reemplazo);
            if (!candidata->bit_uso && !candidata->bit_modificado) {
                free(candidata->contenido);
                candidata->dir_log = direc_log;
                candidata->pid = pid;
                candidata->pagina = pagina;
                candidata->contenido = strdup(contenido);
                candidata->bit_uso = true;
                candidata->bit_modificado = false;
                log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                reemplazo_hecho = true;
            } else {
                puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                vueltas++;
                }
            }

        }
        // 4° pasada: uso=0 y modif=1
        if (!reemplazo_hecho) {
            /*log_info(logger_cpu,"[CLOCK-M]:PASADA NUMERO: 4");
                   log_info(logger_cpu, "[CACHE CLOCK-M] Estado antes del reemplazo:");
        for (int k = 0; k < list_size(cache); k++) {
             entrada_cache* ent = list_get(cache, k);
             log_info(logger_cpu, "↪ Entrada %d: PID=%u Pág=%u Uso=%d Mod=%d", 
             k, ent->pid, ent->pagina, ent->bit_uso, ent->bit_modificado);
             }*/
            vueltas = 0;
            while (vueltas < max_entradas && !reemplazo_hecho) {
                entrada_cache* candidata = list_get(cache, puntero_reemplazo);
                if (!candidata->bit_uso && candidata->bit_modificado) {
                    // El frame lo calculás con tu MMU/algoritmo, ejemplo usando MMU:
                    /*uint32_t marco = 0;
                    if (!tlb_buscar(candidata->pid, candidata->pagina, &marco)) {
                        uint32_t dir_fisica = mmu_traducir(candidata->dir_log, candidata->pid);
                        marco = dir_fisica / config_msj->tam_pagina;
                        tlb_agregar(candidata->pid, candidata->pagina, marco);
                    }
                    log_info(logger_cpu, "PID: %u - Memory Update - Página: %u - Frame: %u",
                        candidata->pid, candidata->pagina, marco);
                    escribir_a_memoria(candidata->pid, candidata->pagina, candidata->contenido, candidata->dir_log);*/
                    uint32_t marco = 0;
                    if (!tlb_buscar(candidata->pid, candidata->pagina, &marco)) {
                        if(max_entradas_tlb!=0) { 
                            log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", candidata->pid, candidata->pagina);
                            }
                        uint32_t dir_fisica = mmu_traducir(candidata->dir_log, candidata->pid);
                        marco = dir_fisica / config_msj->tam_pagina;
                        tlb_agregar(candidata->pid, candidata->pagina, marco);
                    } else { 
                        if(max_entradas_tlb!=0) {
                            log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u",candidata->pid, candidata->pagina);
                        }
                    }
                    log_info(logger_cpu, "PID: %u - Memory Update - Página: %u - Frame: %u",
                        candidata->pid, candidata->pagina, marco);
                    escribir_a_memoria(candidata->pid, candidata->pagina, candidata->contenido, candidata->dir_log);
                    free(candidata->contenido);
                    candidata->dir_log = direc_log;
                    candidata->pid = pid;
                    candidata->pagina = pagina;
                    candidata->contenido = strdup(contenido);
                    candidata->bit_uso = true;
                    candidata->bit_modificado = false;
                    log_info(logger_cpu, "PID: %u - Cache Add - Pagina: %u", pid, pagina);
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    reemplazo_hecho = true;
                } else {
                    puntero_reemplazo = (puntero_reemplazo + 1) % max_entradas;
                    vueltas++;
                }
            }
        }
    

    }

    pthread_mutex_unlock(&mutex_cache);
}

