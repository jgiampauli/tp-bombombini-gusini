#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#include <string.h>
#include <commons/log.h>
#include <commons/config.h>

#include "cpu.h"
#include "conexiones.h"
#include "cpuCliente.h"
#include "ciclo.h"
#include "dispatch.h"
#include <readline/readline.h>
#include "../../utils/include/utilsHandshake.h"

t_log* logger_cpu = NULL;
ConfigCPU config_cpu_data;
t_config* config_cpu = NULL;
int conexion_memoria = -1;
int conexion_kernel_dispatch = -1;
int conexion_kernel_interrupt = -1;
char* cpu_id = NULL;
t_mem_config_msg* config_msj;

void* hilo_escucha_kernel_syscall(void* arg);

void leerConsola(){
    char* leido;
	leido = readline(">> ");
	while(strcmp(leido, "") != 0){
		free(leido);
		leido = readline(">> ");
	}
	free(leido);
}

int main(int argc, char* argv[]) {

    if (argc < 2 || argc > 3) {
        fprintf(stderr, "Uso: %s [identificador] [config (opciones: CPU1-CPU4)]\n", argv[0]);
        return EXIT_FAILURE;
    }

    cpu_id = argv[1];

    char log_file[64];

    sprintf(log_file, "cpu-%s.log", cpu_id);

    logger_cpu = log_create(log_file, "CPU", false, LOG_LEVEL_INFO);

    if (!logger_cpu) {
        fprintf(stderr, "No se pudo crear el logger.\n");
        return EXIT_FAILURE;
    }

    config_cpu = config_create("./cpu.config");

    char archivo_config[64];
    if (argc == 3) {
        snprintf(archivo_config, sizeof(archivo_config), "./%s.config", argv[2]);
    } else {
        snprintf(archivo_config, sizeof(archivo_config), "./cpu.config");
    }

    config_cpu = config_create(archivo_config);

    if (!config_cpu) {
        log_error(logger_cpu, "No se pudo leer el archivo de configuración %s", archivo_config);
        log_destroy(logger_cpu);
        return EXIT_FAILURE;
    } 

    cargar_config();

    signal(SIGINT, (void*)cerrar_todo);

    log_info(logger_cpu, "CPU %s inicializando...", cpu_id);

    conexion_kernel_dispatch = conectar_a_kernel_dispatch(logger_cpu);
    if (conexion_kernel_dispatch == -1) {
        log_error(logger_cpu, "Error al conectar con Kernel Dispatch.");
        cerrar_todo();
    }
    enviar_handshake_cpu(conexion_kernel_dispatch);
    log_info(logger_cpu, "[Dispatch] FD de conexión con kernel dispatch: %d", conexion_kernel_dispatch);


    conexion_kernel_interrupt = conectar_a_kernel_interrupt(logger_cpu);
    if (conexion_kernel_interrupt == -1) {
        log_error(logger_cpu, "Error al conectar con Kernel Interrupt.");
        cerrar_todo();
    }

    enviar_handshake_cpu(conexion_kernel_interrupt);
    log_info(logger_cpu, "[Interrupt] Handshake enviado (CPU ID: %s)", cpu_id);
    
    conexion_memoria = conectar_a_memoria(logger_cpu);
    if (conexion_memoria == -1) {
        log_error(logger_cpu, "Error al conectar con Memoria.");
        //cerrar_todo();
    }

    enviar_handshake_cpu(conexion_memoria);
    log_info(logger_cpu, "[Memoria] Handshake enviado (CPU ID: %s)", cpu_id);

    u_int32_t tam_pagina, niveles_tabla, entradas_tabla;

    recibir_protocolo_memoria(conexion_memoria ,&tam_pagina, &niveles_tabla, &entradas_tabla);

    config_msj = malloc(sizeof(t_mem_config_msg));
    if (!config_msj) {
        log_error(logger_cpu, "No se pudo asignar memoria para config_msj.");
        cerrar_todo();
        return EXIT_FAILURE;
    }
    config_msj->tam_pagina=tam_pagina;
    config_msj->entradas_por_tabla=entradas_tabla;
    config_msj->cantidad_niveles=niveles_tabla;

    cache_init(config_cpu_data.entradas_cache,config_cpu_data.reemplazo_cache, config_cpu_data.entradas_tlb);
    tlb_init(config_cpu_data.entradas_tlb, config_cpu_data.reemplazo_tlb);
    mmu_init(conexion_memoria,config_msj,logger_cpu);
    
    t_args_dispatch* args_dispatch = malloc(sizeof(t_args_dispatch));
    args_dispatch->socket = conexion_kernel_dispatch;
    args_dispatch->logger = logger_cpu;


    pthread_t hilo_kernel_dispatch;
    pthread_create(&hilo_kernel_dispatch, NULL, hilo_escucha_kernel_cpu, args_dispatch);
    pthread_detach(hilo_kernel_dispatch);

    t_args_dispatch* args_dispatch_2= malloc(sizeof(t_args_dispatch));
    args_dispatch_2->socket = conexion_kernel_interrupt;
    args_dispatch_2->logger = logger_cpu;

    pthread_t hilo_interrupt;
    pthread_create(&hilo_interrupt, NULL, hilo_escucha_interrupt, args_dispatch_2);
    pthread_detach(hilo_interrupt);

    pause();
    
    cerrar_todo();
    
    return 0;
}

/////////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////////

void cerrar_todo() {
    log_info(logger_cpu, "Cerrando CPU %s...", cpu_id);

    if (conexion_memoria != -1) close(conexion_memoria);
    if (conexion_kernel_dispatch != -1) close(conexion_kernel_dispatch);
    if (conexion_kernel_interrupt != -1) close(conexion_kernel_interrupt);

    if (logger_cpu) log_destroy(logger_cpu);
    if (config_cpu) config_destroy(config_cpu);

    exit(0);
}

void cargar_config() {
    config_cpu_data.ip_memoria = config_get_string_value(config_cpu, "IP_MEMORIA");
    config_cpu_data.puerto_memoria = config_get_string_value(config_cpu, "PUERTO_MEMORIA");
    config_cpu_data.ip_kernel = config_get_string_value(config_cpu, "IP_KERNEL");
    config_cpu_data.puerto_kernel_dispatch = config_get_string_value(config_cpu, "PUERTO_KERNEL_DISPATCH");
    config_cpu_data.puerto_kernel_interrupt = config_get_string_value(config_cpu, "PUERTO_KERNEL_INTERRUPT");
    config_cpu_data.entradas_tlb = config_get_int_value(config_cpu, "ENTRADAS_TLB");

    char *reemplazo_tlb_str = config_get_string_value(config_cpu, "REEMPLAZO_TLB");
    if(strcmp(reemplazo_tlb_str, "FIFO") == 0) {
        config_cpu_data.reemplazo_tlb  = FIFO;
    } else if(strcmp(reemplazo_tlb_str, "LRU") == 0) {
        config_cpu_data.reemplazo_tlb  = LRU;
    } else {
        
        config_cpu_data.reemplazo_tlb  = LRU;
    }

    config_cpu_data.entradas_cache = config_get_int_value(config_cpu, "ENTRADAS_CACHE");
    
    char *reemplazo_cache_str = config_get_string_value(config_cpu, "REEMPLAZO_CACHE");
    if(strcmp(reemplazo_cache_str, "CLOCK") == 0) {
        config_cpu_data.reemplazo_cache = CLOCK;
    } else if(strcmp(reemplazo_cache_str, "CLOCK-M") == 0) {
        config_cpu_data.reemplazo_cache = CLOCK_M;
    } else {
        
        config_cpu_data.reemplazo_cache = CLOCK;
    }
    
    config_cpu_data.retardo_cache = config_get_int_value(config_cpu, "RETARDO_CACHE");
}


void* hilo_escucha_kernel_cpu(void* arg){
    t_args_dispatch* args = (t_args_dispatch*) arg;
    int socket = args->socket;
    t_log* logger = args->logger;

    free(arg);
    int estado = 1;

    while (estado) {
        t_paquete* paquete = recibir_paquete(socket);
        if (!paquete) {
            log_warning(logger, "Kernel desconectada (fd %d)", socket);
            break;
        }

        t_package_kernel_cpu* kernelCpu = deserializar_kernel_cpu(paquete->buffer);
        //log_info(logger, "## PID: %d - PC: %d", kernelCpu->pid, kernelCpu->pc);
        
        bool continuar = true;
        while (continuar) {
            continuar = ciclo_instruccion(kernelCpu->pid, &(kernelCpu->pc));
        }

        pthread_mutex_lock(&mutex_pid_io);
        pid_io = kernelCpu->pid;
        pthread_mutex_unlock(&mutex_pid_io);

        pthread_mutex_lock(&mutex_pc_io);
        pc_io = kernelCpu->pc + 1;
        pthread_mutex_unlock(&mutex_pc_io);

        // uint8_t confirmacion = 1;
        // send(socket, &confirmacion, sizeof(uint8_t), 0);
        free(kernelCpu);
        destruir_paquete(paquete);
    }

    return NULL;
}

void* hilo_escucha_interrupt(void* arg) {
    t_args_dispatch* args = (t_args_dispatch*) arg;
    int socket = args->socket;
    t_log* logger = args->logger;

    free(arg);
    int estado = 1;

    while (estado) {
        t_paquete* paquete = recibir_paquete(socket);
        if (!paquete) {
            log_warning(logger, "Kernel desconectada (fd %d)", socket);
            break;
        }

        t_package_kernel_cpu* kernelCpu = deserializar_kernel_cpu(paquete->buffer);
        log_info(logger, "Interrupción Recibida: ## Llega interrupción al puerto Interrupt.");
        log_info(logger, "## PID: %d - PC: %d", kernelCpu->pid, kernelCpu->pc);
        
        pthread_mutex_lock(&mutex_interrupt);
        hay_interrupt = 1;
        pthread_mutex_unlock(&mutex_interrupt);
        
        // uint8_t confirmacion = 1;
        // send(socket, &confirmacion, sizeof(uint8_t), 0);
        free(kernelCpu);
        destruir_paquete(paquete);
    }

    return NULL;
}

void recibir_protocolo_memoria(int socket, u_int32_t* tam_pagina, u_int32_t* niveles_tabla, u_int32_t* entradas_tabla) {
    t_paquete* paquete = recibir_paquete(socket);
    if (paquete == NULL || paquete->buffer == NULL) {
        log_error(logger_cpu, "[Memoria] Error al recibir el paquete del protocolo de inicio.");
        return;
    }

    t_buffer* buffer = paquete->buffer;
    int offset = 0;

    memcpy(entradas_tabla, buffer->stream + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(tam_pagina, buffer->stream + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(niveles_tabla, buffer->stream + offset, sizeof(uint32_t));

    destruir_paquete(paquete);
}

// void* hilo_escucha_kernel_syscall(void* arg){
//     t_args_dispatch* args = (t_args_dispatch*) arg;
//     int socket = args->socket;
//     t_log* logger = args->logger;

//     free(arg);
//     int estado = 1;

//     while (estado) {
//         leerConsola();
//         enviar_handshake_cpu_io(socket);
//         log_info(logger, "[Dispatch] Enviar segundo handshake");
//         leerConsola();
//         enviar_handshake_cpu_io(socket);
//         log_info(logger, "[Dispatch] Handshake enviado (CPU ID: %s)", cpu_id);
//         log_info(logger, "[Dispatch] Handshake IO/CPU enviado (CPU ID: %s)", cpu_id);
//         log_info(logger, "[Dispatch] Enviar tercer handshake");
//         leerConsola();
//         enviar_handshake_cpu_io(socket);
//         log_info(logger, "[Dispatch] Handshake enviado (CPU ID: %s)", cpu_id);
//         log_info(logger, "[Dispatch] Handshake IO/CPU enviado (CPU ID: %s)", cpu_id);
//         log_info(logger, "[Dispatch] Enviar cuarto handshake");
//         leerConsola();
//         enviar_handshake_cpu_io_teclado(socket);
//         log_info(logger, "[Dispatch] Handshake enviado (CPU ID: %s)", cpu_id);
//         log_info(logger, "[Dispatch] Handshake IO/CPU enviado (CPU ID: %s)", cpu_id);
//         leerConsola();
//         enviar_handshake_cpu_io_teclado(socket);
//         log_info(logger, "[Dispatch] Handshake enviado (CPU ID: %s)", cpu_id);
//         log_info(logger, "[Dispatch] Handshake IO/CPU enviado (CPU ID: %s)", cpu_id);
//         leerConsola();
//         enviar_syscall_exit(socket);
//         leerConsola();
//         enviar_syscall_dump(socket, pid_io, pc_io);
//     }

//     return NULL;
// }