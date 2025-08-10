#include <string.h>
#include <stdlib.h>
#include <commons/string.h>
#include <unistd.h>
#include <stdint.h>
#include "instrucciones.h"
#include "cpu.h"
#include "ciclo.h"
#include "cpuIO.h"
#include "cpuKernel.h"

bool ciclo_instruccion(uint32_t pid, uint32_t* pc) {
    if (check_interrupt(pid, *pc)) {
        return false;
    }

    char* linea = fetch(pid, *pc);
    if (!linea) {
        log_error(logger_cpu, "Fallo en fetch para PID %d, PC %u", pid, *pc);
        return false;
    }

    t_instruccion* instruccion = decode(linea);
    free(linea);

    if (!instruccion) {
        log_error(logger_cpu, "Fallo en decode para PID %d, PC %u", pid, *pc);
        return false;
    }

    bool continuar = execute(instruccion, pid, pc);
    destruir_instruccion(instruccion);

    return continuar;
}

char* fetch(uint32_t pid, uint32_t pc) {
    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size = sizeof(uint32_t) * 2;
    buffer->stream = malloc(buffer->size);
        
    int offset = 0;
    memcpy(buffer->stream + offset, &pid, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    memcpy(buffer->stream + offset, &pc, sizeof(uint32_t));

    t_paquete* paquete = crear_paquete(SOLICITAR_INSTRUCCION, buffer);
    if (enviar_paquete(conexion_memoria, paquete) != 0) {
        log_error(logger_cpu, "Fallo al enviar solicitud de instrucción a Memoria");
        destruir_paquete(paquete);
        return NULL;
    }
    destruir_paquete(paquete);

    t_paquete* respuesta = recibir_paquete(conexion_memoria);
    if (!respuesta) {
        log_error(logger_cpu, "No se recibió respuesta de Memoria");
        return NULL;
    }

    if (respuesta->codigo_operacion != INSTRUCCION_SOLICITADA) {
        log_error(logger_cpu, "Respuesta inesperada: %d", respuesta->codigo_operacion);
        destruir_paquete(respuesta);
        return NULL;
    }

    char* instruccion = string_duplicate((char*)respuesta->buffer->stream);

    log_info(logger_cpu, "## PID: %d - FETCH - Program Counter: %d", pid, pc);

    destruir_paquete(respuesta);

    return instruccion;
}

t_instruccion* decode(const char* linea) {
    char** partes = string_split((char*)linea, " ");
    if (!partes || !partes[0]) return NULL;

    t_instruccion* inst = malloc(sizeof(t_instruccion));

    if (strcmp(partes[0], "NOOP") == 0) inst->tipo = INST_NOOP;
    else if (strcmp(partes[0], "WRITE") == 0) inst->tipo = INST_WRITE;
    else if (strcmp(partes[0], "READ") == 0) inst->tipo = INST_READ;
    else if (strcmp(partes[0], "GOTO") == 0) inst->tipo = INST_GOTO;
    else if (strcmp(partes[0], "IO") == 0) inst->tipo = INST_IO;
    else if (strcmp(partes[0], "INIT_PROC") == 0) inst->tipo = INST_INIT_PROC;
    else if (strcmp(partes[0], "DUMP_MEMORY") == 0) inst->tipo = INST_DUMP_MEMORY;
    else if (strcmp(partes[0], "EXIT") == 0) inst->tipo = INST_EXIT;
    else {
        free(inst);
        string_array_destroy(partes);
        return NULL;
    }

    int cant_param = 0;
    for (int i = 1; partes[i] != NULL; i++) cant_param++;

    inst->parametros = malloc(sizeof(char*) * (cant_param + 1));
    for (int i = 0; i < cant_param; i++) {
        inst->parametros[i] = string_duplicate(partes[i + 1]);
    }
    inst->parametros[cant_param] = NULL;

    string_array_destroy(partes);
    return inst;
}

bool execute(t_instruccion* instruccion, uint32_t pid, uint32_t* pc) {
    uint32_t duracion_ms = 0;
    const char* tipo_str[] = {
        "NOOP", "WRITE", "READ", "GOTO",
        "IO", "INIT_PROC", "DUMP_MEMORY", "EXIT"
    };

    char* params_concat = string_new();

    for (int i = 0; instruccion->parametros[i] != NULL; i++) {
        char* tmp = string_from_format("%s%s", i == 0 ? "" : " ", instruccion->parametros[i]);
        string_append(&params_concat, tmp);
        free(tmp);
    }

    log_info(logger_cpu, "## PID: %d - Ejecutando: %s - %s",
             pid,
             tipo_str[instruccion->tipo],
             params_concat[0] != '\0' ? params_concat : "(sin parámetros)");

    free(params_concat);

    switch (instruccion->tipo) {
        case INST_NOOP:
            usleep(1000 * config_cpu_data.retardo_cache);
            (*pc)++;
            break;

        case INST_WRITE: {
            uint32_t dir_log = atoi(instruccion->parametros[0]);
            char* valor = instruccion->parametros[1];
            uint32_t pagina = dir_log / config_msj->tam_pagina;

            if (cache_habilitada()) {
                //log_info(logger_cpu, "INST_WRITE: PID %d - Caché habilitada", pid);
                cache_cargar(pid, pagina, valor, dir_log);
            } else {
                uint32_t marco = 0;
                if (tlb_buscar(pid, pagina, &marco)) {
                    log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u", pid, pagina);
                } else {
                    if(config_cpu_data.entradas_tlb!=0) { 
                        log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", pid, pagina);
                    }
                    uint32_t dir_fisica_tmp = mmu_traducir(dir_log, pid);
                    marco = dir_fisica_tmp / config_msj->tam_pagina;
                    tlb_agregar(pid, pagina, marco);
                }

                int dir_fisica = marco * config_msj->tam_pagina + (dir_log % config_msj->tam_pagina);
                enviar_escritura_a_memoria(pid, dir_fisica, valor);
                t_paquete* paquete_resp_esc = recibir_paquete(conexion_memoria);
                if(!esperar_ok(paquete_resp_esc, logger_cpu)) {
                    log_error(logger_cpu, "Error de escritura en memoria");
                }
                log_info(logger_cpu, "PID %d - Accion: Escribir - Direccion Fisica: %u valor: %s", pid, dir_fisica, valor);

            }

            (*pc)++;
            break;
        }
        case INST_READ: {
            uint32_t dir_log = atoi(instruccion->parametros[0]);
            uint32_t tam = atoi(instruccion->parametros[1]);
            uint32_t pagina = dir_log / config_msj->tam_pagina;

            char* valor = NULL;

            // Primero la CACHE
            if (config_cpu_data.entradas_cache > 0 && cache_leer(pid, pagina, &valor)) {
                log_info(logger_cpu, "PID: %u - Cache Hit - Pagina: %u", pid, pagina);
                log_info(logger_cpu, "PID %d - Accion: Leer - Direccion Fisica: Cache - valor: %s", pid, valor);
            } else {
                if (config_cpu_data.entradas_cache > 0) {log_info(logger_cpu, "PID: %u - Cache Miss - Pagina: %u", pid, pagina);}
                uint32_t marco = 0;
                if (tlb_buscar(pid, pagina, &marco)) {
                    log_info(logger_cpu, "PID %d - TLB HIT - Pagina: %u", pid, pagina);
                } else {
                    if(config_cpu_data.entradas_tlb!=0) { 
                        log_info(logger_cpu, "PID %d - TLB MISS - Pagina: %u", pid, pagina);
                    }
                    uint32_t dir_fisica_tmp = mmu_traducir(dir_log, pid);
                    marco = dir_fisica_tmp / config_msj->tam_pagina;
                    tlb_agregar(pid, pagina, marco);
                }

                int dir_fisica = marco * config_msj->tam_pagina + (dir_log % config_msj->tam_pagina);
                valor = solicitar_lectura_a_memoria(pid, dir_fisica, tam);

                if (config_cpu_data.entradas_cache > 0 && valor != NULL) {
                    cache_cargar_lectura(pid, pagina, valor, dir_log);
                }
            }

            //log_info(logger_cpu, "INST_READ: PID %d - Leer de Dir Log %u; valor: \"%s\"", pid, dir_log, valor);
            free(valor);
            (*pc)++;
            break;
        }
        case INST_GOTO:
            *pc = atoi(instruccion->parametros[0]);
            break;

        case INST_IO: {
            duracion_ms = 300;
            for (int i = 0; i < duracion_ms; i += 10) {
                usleep(10 * 1000);
                if (check_interrupt(pid, *pc)) {
                    log_info(logger_cpu, "[INTERRUPT] Desalojo DURANTE IO - PID=%d PC=%d", pid, *pc);
                    return false;
                }
            }

            if (check_interrupt(pid, *pc)) {
                log_info(logger_cpu, "[INTERRUPT] Desalojo ANTES syscall IO - PID=%d PC=%d", pid, *pc);
                return false;
            }

            char* dispositivo = instruccion->parametros[0];
            uint32_t tiempo = atoi(instruccion->parametros[1]);
            enviar_syscall_io_al_kernel(pid, dispositivo, tiempo, *pc + 1);
            return false;
        }

        case INST_INIT_PROC: {
            if (check_interrupt(pid, *pc)) {
                log_info(logger_cpu, "[INTERRUPT] Desalojo ANTES syscall INIT_PROC - PID=%d PC=%d", pid, *pc);
                return false;
            }
            char* pseudocodigo = instruccion->parametros[0];
            uint32_t tamanio = atoi(instruccion->parametros[1]);
            enviar_syscall_init_proc(conexion_kernel_dispatch, pseudocodigo, tamanio, pid, *pc + 1);
            return false;
        }

        case INST_DUMP_MEMORY: {
            duracion_ms = 300;
            for (int i = 0; i < duracion_ms; i += 10) {
                usleep(10 * 1000);
                if (check_interrupt(pid, *pc)) {
                    log_info(logger_cpu, "[INTERRUPT] Desalojo DURANTE DUMP - PID=%d PC=%d", pid, *pc);
                    return false;
                }
            }

            if (check_interrupt(pid, *pc)) {
                log_info(logger_cpu, "[INTERRUPT] Desalojo ANTES syscall DUMP - PID=%d PC=%d", pid, *pc);
                return false;
            }

            enviar_syscall_dump(conexion_kernel_dispatch, pid, *pc + 1);
            return false;
        }

        case INST_EXIT: {
            duracion_ms = 300;
            for (int i = 0; i < duracion_ms; i += 10) {
                usleep(10 * 1000);
                if (check_interrupt(pid, *pc)) {
                    log_info(logger_cpu, "[INTERRUPT] Desalojo DURANTE EXIT - PID=%d PC=%d", pid, *pc);
                    return false;
                }
            }

            if (check_interrupt(pid, *pc)) {
                log_info(logger_cpu, "[INTERRUPT] Desalojo ANTES syscall EXIT - PID=%d PC=%d", pid, *pc);
                return false;
            }

            enviar_syscall_exit(conexion_kernel_dispatch, pid, *pc + 1);
            return false;
        }

        default:
            log_error(logger_cpu, "[ERROR] Instrucción no reconocida");
            return false;
    }
    return true;
}


void enviar_escritura_a_memoria(uint32_t pid, uint32_t direccion, const char* valor) {
    uint32_t tam_valor = strlen(valor);
    uint32_t total_size = sizeof(uint32_t) * 3 + tam_valor;

    // Armar buffer del stream
    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size = total_size;
    buffer->offset = 0;
    buffer->stream = malloc(total_size);

    int offset = 0;
    memcpy(buffer->stream + offset, &pid, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(buffer->stream + offset, &direccion, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(buffer->stream + offset, &tam_valor, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(buffer->stream + offset, valor, tam_valor);

    // Crear y enviar paquete
    t_paquete* paquete = crear_paquete(WRITE, buffer);
    enviar_paquete(conexion_memoria, paquete);

    //log_info(logger_cpu, "[WRITE] PID %u -> Dir %u = \"%s\"", pid, direccion, valor);
    //log_info(logger_cpu, "[WRITE] Enviando paquete de %u bytes a Memoria", paquete->buffer->size);
    log_info(logger_cpu, "PID %d - Accion: Escribir - Direccion Fisica: %u valor:\"%s\"", pid, direccion, valor);

    destruir_paquete(paquete);
}

char* solicitar_lectura_a_memoria(uint32_t pid, uint32_t dir_fisica, uint32_t tamanio)
{
    uint32_t sz = sizeof(uint32_t) * 3;


    t_buffer* buf = malloc(sizeof(t_buffer));
    buf->size   = sz;
    buf->offset = 0;
    buf->stream = malloc(sz);

    int off = 0;

    memcpy(buf->stream + off, &pid,  sizeof(uint32_t));  off += sizeof(uint32_t);
    memcpy(buf->stream + off, &dir_fisica,  sizeof(uint32_t));  off += sizeof(uint32_t);
    memcpy(buf->stream + off, &tamanio,sizeof(uint32_t));

    //log_info(logger_cpu,
   //     "[READ‑REQ] PID=%u DIR_FISICA=%u | tamanio=%u | BufferSize=%u bytes (dir_fisica=%u,tamanio=%u)", pid,
   //     dir_fisica, tamanio, sz, dir_fisica, tamanio);

    //log_info(logger_cpu, "[READ‑REQ] DirFísica=%u | Tam=%u", dir_fisica, tamanio);

    t_paquete* req = crear_paquete(READ, buf);
    enviar_paquete(conexion_memoria, req);
    destruir_paquete(req);

    t_paquete* resp = recibir_paquete(conexion_memoria);
    if (!resp) {
        //log_error(logger_cpu, "[READ‑RESP] No se recibió respuesta de memoria");
        return NULL;
    }

    if (resp->codigo_operacion != READ) {
        //log_error(logger_cpu, "[READ‑RESP] Código inesperado: %d", resp->codigo_operacion);
        destruir_paquete(resp);
        return NULL;
    }

    uint32_t tam_recibido = 0;
    off = 0;
    memcpy(&tam_recibido, resp->buffer->stream + off, sizeof(uint32_t));
    off += sizeof(uint32_t);

    char* valor = malloc(tam_recibido + 1);
    memcpy(valor, resp->buffer->stream + off, tam_recibido);
    valor[tam_recibido] = '\0';

    //log_info(logger_cpu, "[READ‑RESP] Valor recibido \"%s\" (%u bytes)", valor, tam_recibido);
    log_info(logger_cpu, "PID %d - Accion: Leer - Direccion Fisica: %u valor: \"%s\"", pid, dir_fisica, valor);

    destruir_paquete(resp);
    return valor;
}

void enviar_syscall_io_al_kernel(uint32_t pid, const char* dispositivo, uint32_t tiempo, uint32_t pc) {
    t_paquete* paquete = crear_paquete_handshake_syscall_cpu_io(pid, (char*)dispositivo, INIT_IO, INST_IO, tiempo, cpu_id, pc);    

    
    uint32_t bytes = 0;
    void* serializado = serializar_paquete_syscall_cpu_io(paquete, &bytes);

    send(conexion_kernel_dispatch, serializado, bytes, 0);

    destruir_paquete_syscall_cpu_io(paquete);
    free(serializado);  
}

void enviar_syscall_init_proc(int socket, char* pseudocodigo, uint32_t tamanio, uint32_t pid, uint32_t pc ) {
    t_paquete* paquete = crear_paquete_syscall_init_proc(INIT_PROC, pseudocodigo, tamanio, cpu_id, pid, pc);
    uint32_t bytes = 0;
    void* a_enviar = serializar_paquete_syscall_cpu_io(paquete, &bytes);
    send(socket, a_enviar, bytes, 0);
    destruir_paquete_syscall_cpu_io(paquete);
    free(a_enviar);
}

bool syscall_exit(uint32_t pid, uint32_t* pc) {
    log_info(logger_cpu, "[EXIT] PID %d finalizado correctamente", pid);

    t_paquete* paquete = crear_paquete_syscall_exit(INIT_EXIT, cpu_id, pid, *pc);
    uint32_t bytes = 0;
    void* a_enviar = serializar_paquete_syscall_cpu_io(paquete, &bytes);
    send(conexion_kernel_dispatch, a_enviar, bytes, 0);

    destruir_paquete_syscall_cpu_io(paquete);
    free(a_enviar);

    return false;
}

void enviar_syscall_dump(int socket, uint32_t pid, uint32_t pc) {
    t_paquete* paquete = crear_paquete_syscall_exit(INIT_DUMP_MEMORY, cpu_id, pid, pc);
    uint32_t bytes = 0;
    void* a_enviar = serializar_paquete_syscall_cpu_io(paquete, &bytes);
    send(socket, a_enviar, bytes, 0);
    destruir_paquete_syscall_cpu_io(paquete);
    free(a_enviar);
}

void enviar_syscall_exit(int socket, uint32_t pid, uint32_t pc){

    t_paquete* paquete = crear_paquete_syscall_exit(INIT_EXIT, cpu_id, pid, pc);

    uint32_t bytes = 0;
    void* a_enviar = serializar_paquete_syscall_cpu_io(paquete, &bytes);
    send(socket, a_enviar, bytes, 0);
    destruir_paquete_syscall_cpu_io(paquete);
    free(a_enviar);

}


bool check_interrupt(uint32_t pid, uint32_t pc) {
    pthread_mutex_lock(&mutex_interrupt);
    bool interrumpido = hay_interrupt;
    pthread_mutex_unlock(&mutex_interrupt);

    if (interrumpido) {
        log_info(logger_cpu, "[INTERRUPT] Desalojo detectado en PID=%d PC=%d", pid, pc);
        t_paquete* paquete = crear_paquete_syscall_exit(DEVOLVER_PCB, cpu_id,pid, pc);
        uint32_t bytes;
        void* serializado = serializar_paquete_syscall_cpu_io(paquete, &bytes);
        send(conexion_kernel_interrupt, serializado, bytes, 0);
        destruir_paquete_kernel_cpu(paquete);
        free(serializado);
        hay_interrupt = 0;
    }
    return interrumpido;
}