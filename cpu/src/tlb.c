#include "tlb.h"
#include <stdlib.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <pthread.h>

static t_list* tlb = NULL;
static int max_entradas = 0;
static pthread_mutex_t mutex_tlb;

extern t_log* logger_cpu;

static algoritmo_tlb politica_tlb; 

/*static void log_tlb_estado(const char* contexto) {
    log_info(logger_cpu, "[TLB] Estado %s:", contexto);
    for (int i = 0; i < list_size(tlb); i++) {
        entrada_tlb* entrada = list_get(tlb, i);
        log_info(logger_cpu, "  [%d] PID=%u Página=%u Marco=%u", i, entrada->pid, entrada->pagina, entrada->marco);
    }
}*/

void tlb_init(int entradas, algoritmo_tlb politica) {
    tlb = list_create();
    max_entradas = entradas;
    politica_tlb = politica;
    pthread_mutex_init(&mutex_tlb, NULL);
}

void tlb_destroy(void) {
    list_destroy_and_destroy_elements(tlb, free);
    pthread_mutex_destroy(&mutex_tlb);
}

bool tlb_buscar(uint32_t pid, uint32_t pagina, uint32_t* marco) {
    if (max_entradas == 0) return false;

    pthread_mutex_lock(&mutex_tlb);
    for (int i = 0; i < list_size(tlb); i++) {
        entrada_tlb* entrada = list_get(tlb, i);
        if (entrada->pid == pid && entrada->pagina == pagina) {
            *marco = entrada->marco;

            if (politica_tlb == LRU) {
                // Para LRU, mover al final.
                list_remove(tlb, i);
                list_add(tlb, entrada);
                //log_info(logger_cpu, "TLB LRU update: PID=%u Pagina=%u", pid, pagina);
            }

            // log_info(logger_cpu, "TLB Hit: PID=%u - Pagina=%u", pid, pagina);
            pthread_mutex_unlock(&mutex_tlb);
            return true;
        }
    }

    // log_info(logger_cpu, "TLB Miss: PID=%u - Pagina=%u", pid, pagina);
    pthread_mutex_unlock(&mutex_tlb);
    return false;
}

void tlb_agregar(uint32_t pid, uint32_t pagina, uint32_t marco) {
    if (max_entradas == 0) return;

    pthread_mutex_lock(&mutex_tlb);
    if (list_size(tlb) >= max_entradas) {
        //log_tlb_estado("ANTES del reemplazo TLB");

        list_remove_and_destroy_element(tlb, 0, free); // FIFO

        //log_tlb_estado("DESPUÉS del reemplazo TLB");
    }

    entrada_tlb* nueva = malloc(sizeof(entrada_tlb));
    nueva->pid = pid;
    nueva->pagina = pagina;
    nueva->marco = marco;

    list_add(tlb, nueva);
    pthread_mutex_unlock(&mutex_tlb);
}

void tlb_reset(void) {
    pthread_mutex_lock(&mutex_tlb);
    list_clean_and_destroy_elements(tlb, free);
    pthread_mutex_unlock(&mutex_tlb);
}

void tlb_reset_pid(uint32_t pid) {
    pthread_mutex_lock(&mutex_tlb);
    t_list* nuevas = list_create();

    for (int i = 0; i < list_size(tlb); i++) {
        entrada_tlb* entrada = list_get(tlb, i);
        if (entrada->pid != pid) {
            list_add(nuevas, entrada);
        } else {
            free(entrada);
        }
    }

    list_destroy(tlb);
    tlb = nuevas;

    pthread_mutex_unlock(&mutex_tlb);
}

/*void tlb_agregar(uint32_t pid, uint32_t pagina, uint32_t marco) {
    if (max_entradas == 0) return;

    pthread_mutex_lock(&mutex_tlb);
    if (list_size(tlb) >= max_entradas) {
        list_remove_and_destroy_element(tlb, 0, free); // FIFO
    }

    entrada_tlb* nueva = malloc(sizeof(entrada_tlb));
    nueva->pid = pid;
    nueva->pagina = pagina;
    nueva->marco = marco;

    list_add(tlb, nueva);
    pthread_mutex_unlock(&mutex_tlb);
}*/