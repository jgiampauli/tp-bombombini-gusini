#include "cpu_mmu.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/socket.h>

static int sock_memoria = -1;
static t_mem_config_msg cfg_mmu;
static t_log* logger_cpu;

void mmu_init(int sock, t_mem_config_msg* config_msj, t_log* logger) {
    sock_memoria = sock;
    cfg_mmu = *config_msj;
    logger_cpu = logger;
    log_info(logger_cpu,
      "MMU init: tam_pagina=%u, niveles=%u, entradas_por_tabla=%u",
      cfg_mmu.tam_pagina,
      cfg_mmu.cantidad_niveles,
      cfg_mmu.entradas_por_tabla);
}

t_paquete* mmu_crear_paquete_indices(int pid, uint32_t *indices, uint32_t niveles) {
    t_paquete* paquete = malloc(sizeof(t_paquete));
    if (!paquete) return NULL;
    serializar_pedido_marco(paquete, pid, indices, niveles);
    return paquete;
}

void serializar_pedido_marco(t_paquete* paquete, int pid, uint32_t *indices, uint32_t niveles) {
    paquete->codigo_operacion = ACCESO_A_PAGINA;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int) + sizeof(uint32_t) * niveles;
    paquete->buffer->stream = malloc(paquete->buffer->size);

    char* indices_str = string_new();
    for (uint32_t i = 0; i < niveles; i++) {
        char* indice_str = string_from_format("%s%u", i == 0 ? "" : ", ", indices[i]);
        string_append(&indices_str, indice_str);
        free(indice_str);
    }

    log_info(logger_cpu, "Serializando pedido de marco - PID: %d, Índices: [%s], Niveles: %u", pid, indices_str, niveles);
    free(indices_str);

    int offset = 0;
    memcpy(paquete->buffer->stream + offset, &pid, sizeof(int));
    offset += sizeof(int);
    memcpy(paquete->buffer->stream + offset, indices, sizeof(uint32_t) * niveles);
}

int mmu_extraer_frame(t_paquete* paquete) {
    if (!paquete || !paquete->buffer || !paquete->buffer->stream) {
        log_error(logger_cpu, "mmu_extraer_frame: paquete inválido (NULL)");
        return -1;
    }


    if (paquete->buffer->size < sizeof(int)) {
        log_error(logger_cpu, "mmu_extraer_frame: tamaño del buffer insuficiente (%u < %lu)",
                paquete->buffer->size, sizeof(int));
        return -1;
    }

    int frame = 0;
    memcpy(&frame, paquete->buffer->stream, sizeof(int));
    return frame;
}

void mmu_destruir_paquete(t_paquete* paquete) {
    if (!paquete) return;
    if (paquete->buffer) {
        free(paquete->buffer->stream);
        free(paquete->buffer);
    }
    free(paquete);
}

int mmu_traducir(uint32_t dir_logica, int pid) {
    if (sock_memoria < 0) {
        log_error(logger_cpu, "MMU no inicializada");
        return -1;
    }

    uint32_t n      = cfg_mmu.cantidad_niveles;
    uint32_t page   = dir_logica / cfg_mmu.tam_pagina;
    uint32_t offset = dir_logica % cfg_mmu.tam_pagina;
    uint32_t indices[n];

    for (uint32_t lvl = 0; lvl < n; lvl++) {
        uint32_t exp = n - lvl - 1;
        uint32_t div = (uint32_t) pow(cfg_mmu.entradas_por_tabla, exp);
        indices[lvl] = (page / div) % cfg_mmu.entradas_por_tabla;
    }

    t_paquete* req = mmu_crear_paquete_indices(pid, indices, n);
    if (!req) {
        log_error(logger_cpu, "Error al crear el paquete para ACCESO_A_PAGINA");
        return -1;
    }

    uint32_t total_size = 1 + sizeof(uint32_t) + req->buffer->size;
    void* msg = malloc(total_size);
    int off = 0;
    memcpy(msg + off, &req->codigo_operacion, 1); off += 1;
    memcpy(msg + off, &req->buffer->size, sizeof(uint32_t)); off += sizeof(uint32_t);
    memcpy(msg + off, req->buffer->stream, req->buffer->size);

    if (send(sock_memoria, msg, total_size, 0) != total_size) {
        log_error(logger_cpu, "MMU: fallo al enviar ACCESO_A_PAGINA");
        free(msg);
        mmu_destruir_paquete(req);
        return -1;
    }

    free(msg);
    mmu_destruir_paquete(req);

    t_paquete* resp = recibir_paquete(sock_memoria);

    if (resp->codigo_operacion != RESPUESTA_MARCO) {
        log_error(logger_cpu, "MMU: código operación inesperado: %d", resp->codigo_operacion);
        goto err;
    }

    int frame = mmu_extraer_frame(resp);
    mmu_destruir_paquete(resp);

    if (frame == -1) {
        log_error(logger_cpu, "MMU: recibió frame -1, dirección inválida");
        return -1;
    }

    log_info(logger_cpu,"PID: %u - OBTENER MARCO - Pagina: %u - Marco: %d", pid ,page, frame);

    return frame * cfg_mmu.tam_pagina + offset;
    err:
    log_error(logger_cpu, "MMU: error recibiendo RESPUESTA_MARCO");
    if (resp) {
        if (resp->buffer) {
            free(resp->buffer->stream);
            free(resp->buffer);
        }
        free(resp);
    }
    return -1;
}



