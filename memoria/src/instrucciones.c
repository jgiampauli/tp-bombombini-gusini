#include "instrucciones.h"


void deserializar_instruccion(t_buffer* payload,uint32_t* pid, uint32_t* pc){ 
    *pid = recibir_uint32(payload);
    *pc = recibir_uint32(payload);
}

char* obtener_instruccion(uint32_t pid, uint32_t pc) {
    char key_pid[16];
    sprintf(key_pid, "%u", pid);
    t_list* instrucciones = NULL;

    t_proceso_mem* proceso = buscar_proceso_por_pid_mem(pid);
    if(!proceso) return NULL;
    instrucciones = proceso->instrucciones;
    if (!instrucciones) {
        log_error(logger, "PID %u no encontrado en diccionario de instrucciones", pid);
        return NULL;
    }

    if (pc >= list_size(instrucciones)) {
        log_error(logger, "PC %u fuera de rango para PID %u (cant instrucciones: %d)", pc, pid, list_size(instrucciones));
        return NULL;
    }

    if(!list_is_empty(instrucciones)){
        return list_get(instrucciones, pc);
    }
    return NULL;
}

char* buscar_instruccion(t_buffer* payload){
    uint32_t pid, pc;

    deserializar_instruccion(payload, &pid, &pc);
    char* instruccion = obtener_instruccion(pid, pc);
    if(!instruccion) {
        return NULL;
    }
    else {
        t_proceso_mem* proceso = buscar_proceso_por_pid_mem(pid);
        aumentar_metrica(proceso->metricas, "INSTRUCCIONES_SOLICITADAS");
        log_info(logger, "## PID: %d - Obtener instrucción: %d - Instrucción: %s", pid, pc, instruccion);
        return instruccion;
    } 
}