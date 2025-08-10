#include "kernelCliente.h"
#include "kernelMutex.h"


int conectar_cliente(char* ip, char* puerto, t_log* logger, char* nombre) {
    struct addrinfo hints, *servinfo;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(ip, puerto, &hints, &servinfo) != 0) {
        log_error(logger, "[%s] Error en getaddrinfo", nombre);
        return -1;
    }

    int sock = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);
    if (connect(sock, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
        log_error(logger, "[%s] No se pudo conectar", nombre);
        freeaddrinfo(servinfo);
        close(sock);
        return -1;
    }

    log_info(logger, "[%s] Conectado a %s:%s", nombre, ip, puerto);
    freeaddrinfo(servinfo);
    return sock;
}

int conectar_a_memoria(char* ip, char* puertoMemoria, t_log* logger) {
    return conectar_cliente(
        ip,
        puertoMemoria,
        logger, "Memoria"
    );
}

void identificar_a_memoria(int socket){
    t_paquete* paquete = crear_paquete_handshake("Kernel", HANDSHAKE, KERNEL);
    uint32_t stream_size;
    void* stream = serializar_paquete(paquete, &stream_size);
    send(socket, stream, stream_size, 0);

    free(stream);
    destruir_paquete(paquete);

}

t_proceso_en_new* buscar_proceso_por_pid(t_list* lista, int pid) {
    for (int i = 0; i < list_size(lista); i++) {
        t_proceso_en_new* proceso = list_get(lista, i);
        if (proceso->pcb->pid == pid) {
            return proceso;
        }
    }
    return NULL;
}

void destruir_t_package_io(t_package_io* paquete) {
    if (paquete == NULL)
        return;
    if (paquete->nombre != NULL)
        free(paquete->nombre);
    free(paquete);
}

void* enviar_handshake_kernel_io(void* arg) {
    // pthread_mutex_unlock(&mutex_syscall_desalojo);
    t_args_kernel_io* args = (t_args_kernel_io*) arg;
    int socket = args->socket_servidor;
    t_log* logger = args->logger;
    char* nombre_modulo = strdup(args->nombre);
    uint32_t timer = args->timer;
    uint32_t pid = args->pid;
    uint32_t pc = args->pc;
    t_io* io = args->t_dispositivo;
    char* nombreCpu = strdup(args->nombreCpu);
    pthread_mutex_lock(&mutex_handshake_io);

    int estado = 1;
    t_proceso_en_new* pcb_a_exec = NULL;
    char* estado_origen = NULL;

    while (estado) {
        if (!list_is_empty(exec)) {
            pcb_a_exec = buscar_proceso_por_pid(exec, args->pid);
            if (pcb_a_exec != NULL) {
                estado_origen = "EXEC";
                list_remove_element(exec, pcb_a_exec);
                break;
            }
        }

        if (!list_is_empty(blocked)) {
            pcb_a_exec = buscar_proceso_por_pid(blocked, args->pid);
            if (pcb_a_exec != NULL) {
                estado_origen = "BLOCKED";
                break;
            }
        }

        if (!list_is_empty(suspBlocked)) {
            pcb_a_exec = buscar_proceso_por_pid(suspBlocked, args->pid);
            if (pcb_a_exec != NULL) {
                estado_origen = "SUSP_BLOCKED";
                break;
            }
        }

        estado = 0;
    }

    if (pcb_a_exec != NULL) {
        log_info(logger, "[HANDSHAKE_IO] Proceso hallado - PID=%d PC=%d Origen=%s",
                 pcb_a_exec->pcb->pid, pc, estado_origen);

        if (strcmp(estado_origen, "EXEC") == 0) {
            if (!list_is_empty(cpus_conectadas)) {
                // Protección del acceso a la lista de CPUs
                pthread_mutex_lock(&mutex_cpu_conectadas);
                t_cpu_conectada* cpu = buscar_cpu_por_nombre(nombreCpu);
                if (cpu != NULL) {
                    cpu->disponible = true;
                }
                pthread_mutex_unlock(&mutex_cpu_conectadas);
            }

            pcb_a_exec->estado = BLOCKED;
            pcb_a_exec->pcb->pc = pc;
            int* contadorBlocked = dictionary_get(pcb_a_exec->pcb->mestado, "BLOCKED");
            if (contadorBlocked) (*contadorBlocked)++;

            t_temporal* tiempoExec = dictionary_get(pcb_a_exec->pcb->mtiempo, "EXEC");
            if (tiempoExec) temporal_stop(tiempoExec);

            pthread_mutex_lock(&mutex_cola_blocked);
            list_add(blocked, pcb_a_exec);
            pthread_mutex_unlock(&mutex_cola_blocked);

            log_info(logger, "PID (%d) pasa de EXEC a BLOCKED - PC=%d",
                     pcb_a_exec->pcb->pid, pcb_a_exec->pcb->pc);
            log_info(logger, "PID (%d) - Bloqueado por IO: %s",
                     pcb_a_exec->pcb->pid, nombre_modulo);



            if (strcmp(cfg.algoritmoCortoPlazo, "FIFO") != 0) {
                temporal_stop(pcb_a_exec->inicioRafaga);
                int64_t milisegundos = temporal_gettime(pcb_a_exec->inicioRafaga);
                temporal_destroy(pcb_a_exec->inicioRafaga);
                pcb_a_exec->inicioRafaga = NULL;
                pcb_a_exec->estimacionRafaga =
                    cfg.alfa * (double)milisegundos
                    + (1 - cfg.alfa) * pcb_a_exec->estimacionRafaga;
                pcb_a_exec->tiempoRestante = pcb_a_exec->estimacionRafaga;
            }
            t_temporal* tiempoBlocked = dictionary_get(pcb_a_exec->pcb->mtiempo, "BLOCKED");
            if (tiempoBlocked) temporal_resume(tiempoBlocked);
            pcb_a_exec->timerBlocked = temporal_create();
        }

        pthread_mutex_lock(&mutex_pid_susBloqueo);
        pid_susBloqueo = pcb_a_exec->pcb->pid;
        pthread_mutex_unlock(&mutex_pid_susBloqueo);

        static t_args_planificador_corto args_planificador_corto;
        args_planificador_corto.socket = socketMemoriaSyscall;
        args_planificador_corto.cfg = cfg;
        args_planificador_corto.logger = logger;


        pthread_t hilo_planificador_mediano;

        if (pthread_create(&hilo_planificador_mediano, NULL, planificarMedianoPlazo, (void*) &args_planificador_corto) != 0) {
            perror("Error al crear hilo del planificador de Mediano Plazo");
            exit(EXIT_FAILURE);
        }
        pthread_detach(hilo_planificador_mediano);

        sem_post(&sem_procesos_en_blocked);
    }

    pthread_mutex_unlock(&mutex_syscall_desalojo);  
    sem_post(&sem_exit);
    sem_post(&sem_procesos_en_ready);

    free(args->nombre);
    free(args->nombreCpu);
    free(args);

    if (!io || socket <= 0) {
        log_error(logger, "Socket inválido o estructura IO nula para %s", nombre_modulo);
        free(nombre_modulo);
        pthread_mutex_unlock(&mutex_handshake_io);
        return NULL;
    }

    pthread_mutex_unlock(&mutex_handshake_io);
    t_paquete* paquete = crear_paquete_handshake_syscall_cpu_io_prueba(nombre_modulo, HANDSHAKE, INST_IO, timer, pid);
    uint32_t bytes = 0;
    void* a_enviar = serializar_paquete_syscall_cpu_io(paquete, &bytes);

    ssize_t enviados = send(socket, a_enviar, bytes, 0);
    destruir_paquete_syscall_cpu_io(paquete);
    free(a_enviar);

    pthread_mutex_lock(&mutex_diccionario_io); // Protejo la lista
    t_instancia_io* instancia_t = NULL;
    for (int i = 0; i < list_size(io->instancias); i++) {
        t_instancia_io* inst = list_get(io->instancias, i);
        if (inst && inst->socket_fd == socket) {
            instancia_t = inst;
            break;
        }
    }
    pthread_mutex_unlock(&mutex_diccionario_io);

    if (!instancia_t) {
        log_error(logger, "No se encontró la instancia de IO para el socket %d", socket);
        return NULL;
    }

    // 2. Ahora sí: lock antes de usar el socket
    pthread_mutex_lock(&instancia_t->mutex);
    paquete = recibir_paquete(socket);
    pthread_mutex_unlock(&instancia_t->mutex);
    if (!paquete) {
        log_warning(logger, "IO desconectada (fd %d)", socket);
        free(nombre_modulo);
        free(nombreCpu);
        return NULL;
    }

    t_package_io* dispositivo_io = deserializar_nombre_cpu_io_kernel(paquete->buffer);
    if (dispositivo_io == NULL) {
        log_error(logger, "Fallo al deserializar paquete de IO.");
        destruir_paquete(paquete);
        free(nombre_modulo);
        free(nombreCpu);
        return NULL;
    }

    log_info(logger, "PID(%d) finalizó IO y pasa a READY", dispositivo_io->pid);

    pthread_mutex_lock(&mutex_pid_bloqueo);
    pid_bloqueo = dispositivo_io->pid;
    pthread_mutex_unlock(&mutex_pid_bloqueo);

    destruir_t_package_io(dispositivo_io);
    t_args_planificador_corto* datos = malloc(sizeof(t_args_planificador_corto));
    datos->logger = logger;
    datos->socket = socket;

    pthread_t hilo_monitoreo;
    pthread_create(&hilo_monitoreo, NULL, termina_IO, (void*) datos);
    pthread_detach(hilo_monitoreo);

    sem_post(&sem_ioTerminada);

    if (enviados <= 0) {
        log_warning(logger, "[%s] Error al enviar syscall a socket %d", nombre_modulo, socket);
        goto desconectado;
    }

    pthread_mutex_lock(&mutex_diccionario_io);
    t_instancia_io* instancia = NULL;
    for (int i = 0; i < list_size(io->instancias); i++) {
        t_instancia_io* inst = list_get(io->instancias, i);
        if (inst && inst->socket_fd == socket) {
            instancia = inst;
            break;
        }
    }

    if (instancia) {
        instancia->disponible = false;
    }
    if (instancia && !queue_is_empty(io->cola_bloqueados)) {
        t_dispositivo_io* siguiente = queue_pop(io->cola_bloqueados);

        t_args_kernel_io* nuevos_args = malloc(sizeof(t_args_kernel_io));
        nuevos_args->socket_servidor = instancia->socket_fd;
        nuevos_args->nombre = strdup(nombre_modulo);
        nuevos_args->timer = siguiente->timer;
        nuevos_args->pid = siguiente->pid;
        nuevos_args->pc = siguiente->pc;
        nuevos_args->logger = logger;
        nuevos_args->t_dispositivo = io;
        nuevos_args->nombreCpu = strdup(nombreCpu);
        instancia->pid = siguiente->pid;

        log_info(logger, "[%s] Reasignando proceso PID %d a socket %d", nombre_modulo, siguiente->pid, nuevos_args->socket_servidor);
        pthread_mutex_lock(&mutex_syscall_desalojo);
        pthread_t hilo_nuevo;
        pthread_create(&hilo_nuevo, NULL, enviar_handshake_kernel_io, nuevos_args);
        pthread_detach(hilo_nuevo);

        free(siguiente);
    }

    pthread_mutex_unlock(&mutex_diccionario_io);

    free(nombre_modulo);
    free(nombreCpu);
    destruir_paquete(paquete);
    return NULL;

desconectado:
    pthread_mutex_lock(&mutex_diccionario_io);
    for (int i = 0; i < list_size(io->instancias); i++) {
        t_instancia_io* inst = list_get(io->instancias, i);
        if (inst && inst->socket_fd == socket) {
            list_remove(io->instancias, i);
            free(inst);
            break;
        }
    }

    if (list_is_empty(io->instancias)) {
        t_io* eliminado = dictionary_remove(diccionario_io, nombre_modulo);
        if (eliminado) {
            queue_destroy_and_destroy_elements(eliminado->cola_bloqueados, free);
            list_destroy(eliminado->instancias);
            free(eliminado);
        }
    }
    pthread_mutex_unlock(&mutex_diccionario_io);
    close(socket);
    free(nombre_modulo);
    free(nombreCpu);
    destruir_paquete(paquete);
    return NULL;
}



void* enviar_pseudocodigo_a_memoria(void* arg) {
    t_args_pseudocodigo* args = (t_args_pseudocodigo*) arg;
    int socket = args->socket;
    uint32_t pid = args->pid;
    char* pathArchivo = args->pathArchivo;
    uint32_t tamanio = args->tamanio;

    // Enviar pseudocódigo a memoria
    t_paquete* paquete = crear_paquete_handshake_pseudocodigo(pathArchivo, INIT_PROC, KERNEL, pid, tamanio);
    uint32_t stream_size;
    void* stream = serializar_paquete(paquete, &stream_size);
    send(socket, stream, stream_size, 0);
    free(stream);
    destruir_paquete(paquete);

    // Recibir respuesta de Memoria
    paquete = recibir_paquete(socketMemoriaSyscall);
    if (!paquete) {
        log_error(loggerKernel, "Fallo al recibir paquete");
        return NULL;
    }

    log_info(loggerKernel, "Código de operación recibido: %hhu", paquete->codigo_operacion);

    char* respuesta = malloc(paquete->buffer->size + 1);
    memcpy(respuesta, paquete->buffer->stream, paquete->buffer->size);
    respuesta[paquete->buffer->size] = '\0';

    log_info(loggerKernel, "Respuesta recibida de Memoria: %s", respuesta);

    // Ejemplo: verificar si es OK
    if (strcmp(respuesta, "ok") != 0) {
        log_error(loggerKernel, "Memoria respondió algo inesperado: %s", respuesta);
    }

    free(respuesta);
    destruir_paquete(paquete);

    return NULL;
}

