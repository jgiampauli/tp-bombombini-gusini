#include "kernelSyscall.h"
#include "instrucciones.h"
#include "kernelMemoria.h"
#include "kernelMutex.h"

void invertir_lista(t_list* lista) {
    int size = list_size(lista);
    for (int i = 0; i < size / 2; i++) {
        void* a = list_remove(lista, i);
        void* b = list_remove(lista, size - i - 2);
        list_add_in_index(lista, i, b);
        list_add_in_index(lista, size - i - 1, a);
    }
}

void quitar_cpu_por_fd(int fd_perdido, t_log* logger)
{
    bool _match_fd(void* elem)
    {
        return ((t_cpu_conectada*)elem)->fd_dispatch == fd_perdido;
    }

    pthread_mutex_lock(&mutex_cpu_conectadas);

    t_cpu_conectada* cpu = list_remove_by_condition(cpus_conectadas, _match_fd);

    pthread_mutex_unlock(&mutex_cpu_conectadas);

    if (cpu) {
        log_warning(logger, "CPU desconectada (fd %d) — quitada de la lista", fd_perdido);

        // Cierre de sockets y limpieza de recursos asociados
        close(cpu->fd_dispatch);
        close(cpu->fd_interrupt);
        // si tenés otro socket de interrupt: close(cpu->fd_interrupt);
        // if(cpu->proceso_ejecutando){
        //     pthread_mutex_lock(&mutex_liberar_proceso);
        //     destruir_valor_pcb(cpu->proceso_ejecutando);
        //     pthread_mutex_unlock(&mutex_liberar_proceso);
        // }
        free(cpu->nombre_cpu);
        free(cpu);
    } else {
        log_warning(logger, "Señal de desconexión de fd %d, pero no estaba en la lista", fd_perdido);
    }
}

void* hilo_syscalls_cpu(void* arg) {
    t_args_escucha* args = (t_args_escucha*) arg;
    int fd = args->socket_servidor;
    t_log* logger = args->logger;
    t_package_io* dispositivo_io = NULL;
    t_package_syscall_exit* syscallExit = NULL;
    t_package_syscall_exit* syscallDump = NULL;
    t_package_syscall_init_proc* syscallInit = NULL;
    free(args);

    while (1) {
        t_paquete* paquete = recibir_paquete(fd);
        if (!paquete) {
            log_warning(logger, "CPU desconectada (fd %d)", fd);
            quitar_cpu_por_fd(fd, logger);
            break;
        }

        switch (paquete->codigo_operacion) {
            case INIT_IO:
                pthread_mutex_lock(&mutex_syscall_desalojo);
                dispositivo_io = deserializar_nombre_cpu_io(paquete->buffer);
                log_info(logger, "## (%d) - Solicitó syscall: %s", dispositivo_io->pid, syscall_recibida(paquete->codigo_operacion));
                pthread_mutex_unlock(&mutex_syscall_desalojo);
                procesar_syscall_io(dispositivo_io, logger);  // Esto mueve PCB de EXEC a BLOCKED
                free(dispositivo_io->nombre);
                free(dispositivo_io->nombreCpu);
                free(dispositivo_io);
                break;

            case INIT_PROC:
                syscallInit = deserializar_sycall_init_proc(paquete->buffer);
                log_info(logger, "## (%d) - Solicitó syscall: %s", syscallInit->pid, syscall_recibida(paquete->codigo_operacion));
                pthread_mutex_lock(&mutex_cola_exec);
                procesar_syscall_init_proc(logger, syscallInit->pseudocodigo, syscallInit->tamanio, fd, syscallInit);
                pthread_mutex_unlock(&mutex_cola_exec);
                free(syscallInit->nombre);
                free(syscallInit->pseudocodigo);
                free(syscallInit);
                break;

            case INIT_DUMP_MEMORY:
                pthread_mutex_lock(&mutex_syscall_desalojo);
                if (paquete->buffer->size < sizeof(uint32_t) + sizeof(uint32_t)) {
                    log_error(logger, "Error: buffer recibido muy pequeño para syscall EXIT/DUMP");
                    pthread_mutex_unlock(&mutex_syscall_desalojo);
                    break;
                }
                syscallDump = deserializar_sycall_exit(paquete->buffer);
                log_info(logger, "## (%d) - Solicitó syscall: %s", syscallDump->pid, syscall_recibida(paquete->codigo_operacion));
                procesar_syscall_dump_memory(logger, syscallDump);
                free(syscallDump->nombre);
                free(syscallDump);
                pthread_mutex_unlock(&mutex_syscall_desalojo);
                break;

            case INIT_EXIT:
                if (paquete->buffer->size < sizeof(uint32_t) + sizeof(uint32_t)) {
                    log_error(logger, "Error: buffer recibido muy pequeño para syscall EXIT");
                    pthread_mutex_unlock(&mutex_syscall_desalojo);
                    break;
                }
                syscallExit = deserializar_sycall_exit(paquete->buffer);
                log_info(logger, "## (%d) - Solicitó syscall: %s", syscallExit->pid, syscall_recibida(paquete->codigo_operacion));
                procesar_syscall_exit(logger, syscallExit);
                free(syscallExit->nombre);
                free(syscallExit);
                break;

            default:
                log_error(logger, "Syscall desconocida por el Sistema Operativo");
                break;
        }

        destruir_paquete(paquete);
    }

    close(fd);
    return NULL;
}




void procesar_syscall_io(t_package_io* dispositivo_io, t_log* logger) {

    pthread_mutex_lock(&mutex_diccionario_io);
    t_io* io = dictionary_get(diccionario_io, dispositivo_io->nombre);
    pthread_mutex_unlock(&mutex_diccionario_io);

    if (!list_is_empty(exec)) {

        if (!io) {
            pthread_mutex_lock(&mutex_syscall_desalojo);
            log_warning(logger, "I/O '%s' no conectado. Proceso [%d] -> EXIT", dispositivo_io->nombre, dispositivo_io->pid);

            for (int estado = 0; estado < list_size(exec); estado++) {
                if (!list_is_empty(exec) && !list_is_empty(cpus_conectadas)) {
                    pthread_mutex_lock(&mutex_cpu_conectadas);  // ✅ Protejo
                    t_cpu_conectada* cpu = buscar_cpu_por_nombre(dispositivo_io->nombreCpu);
                    if (cpu != NULL) {
                        t_proceso_en_new* pcb_a_exec = list_get(exec, 0);
                        if (pcb_a_exec->pcb->pid == dispositivo_io->pid) {
                            cpu->disponible = true;
                            pthread_mutex_unlock(&mutex_cpu_conectadas);  // ✅ Libero enseguida
                            pthread_mutex_lock(&mutex_a_exit); 
                            pcb_a_exec = list_remove(exec, 0);
                            pcb_a_exec->estado = EXIT;
                            log_info(logger, "PID (%d) pasa de EXEC a EXIT", pcb_a_exec->pcb->pid);
                            t_temporal* tiempoExec = dictionary_get(pcb_a_exec->pcb->mtiempo, "EXEC");
                            if (tiempoExec) temporal_stop(tiempoExec);


                            pthread_mutex_lock(&mutex_espacio_memoria);
                            enviar_paquete_exit(socketMemoriaSyscall, pcb_a_exec->pcb->pid);
                            t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                            pthread_mutex_unlock(&mutex_espacio_memoria);

                            if (!paquete) {
                                log_error(logger, "Fallo al recibir paquete EXIT");
                            }

                            pthread_mutex_lock(&mutex_esperar_ok);
                            bool ok = esperar_ok(paquete, logger);
                            pthread_mutex_unlock(&mutex_esperar_ok);

                            if (ok) {
                                imprimir_mestado(pcb_a_exec->pcb, logger);
                                pthread_mutex_lock(&mutex_liberar_proceso);
                                destruir_proceso_en_new(pcb_a_exec);
                                pthread_mutex_unlock(&mutex_liberar_proceso);
                                // pthread_mutex_lock(&mutex_espacio_memoria);
                                // espacioMemoria = solicitar_espacio_disponible(logger);
                                // pthread_mutex_unlock(&mutex_espacio_memoria);
                                // log_error(logger, "Espacio en memoria despues del exit %d", espacioMemoria);
                        }pthread_mutex_unlock(&mutex_a_exit); 
                            }
                         else {
                            pthread_mutex_unlock(&mutex_cpu_conectadas);  // ✅ OJO: si no coincide igual libero
                        }
                    } else {
                        pthread_mutex_unlock(&mutex_cpu_conectadas);  // ✅ Si no encontré CPU, libero
                    }
                }
            }

            pthread_mutex_unlock(&mutex_syscall_desalojo);
            sem_post(&sem_exit);
            sem_post(&sem_procesos_en_ready);
            sem_post(&sem_procesos_en_new);
            sem_post(&sem_procesos_en_suspReady);
            return;
        }

        bool instancia_libre_encontrada = false;
        t_instancia_io* instancia_libre = NULL;

        pthread_mutex_lock(&mutex_diccionario_io);
        bool cola_vacia = queue_is_empty(io->cola_bloqueados);
        for (int i = 0; i < list_size(io->instancias); i++) {
            t_instancia_io* inst = list_get(io->instancias, i);
            if (!inst->disponible  && cola_vacia ) {
                instancia_libre_encontrada = true;
                instancia_libre = inst;
                inst->disponible = true;
                inst->pid = dispositivo_io->pid;
                break;
            }
        }
        pthread_mutex_unlock(&mutex_diccionario_io);

        if (instancia_libre_encontrada) {
            pthread_mutex_lock(&mutex_syscall_desalojo);
            t_args_kernel_io* args = malloc(sizeof(t_args_kernel_io));
            args->socket_servidor = instancia_libre->socket_fd;
            args->nombre = strdup(dispositivo_io->nombre);
            args->timer = dispositivo_io->timer;
            args->pid = dispositivo_io->pid;
            args->pc = dispositivo_io->pc;
            args->logger = logger;
            args->t_dispositivo = io;
            args->nombreCpu = strdup(dispositivo_io->nombreCpu);

            log_info(logger, "[IO] Enviando syscall I/O PID=%d PC=%d socket=%d", dispositivo_io->pid, dispositivo_io->pc, args->socket_servidor);

            pthread_t hilo;
            pthread_create(&hilo, NULL, enviar_handshake_kernel_io, args);
            pthread_detach(hilo);
            


        } else {
            pthread_mutex_lock(&mutex_syscall_desalojo);
            t_dispositivo_io* bloqueado = malloc(sizeof(t_dispositivo_io));
            bloqueado->pid = dispositivo_io->pid;
            bloqueado->timer = dispositivo_io->timer;
            bloqueado->pc = dispositivo_io->pc;

            pthread_mutex_lock(&mutex_diccionario_io);
            queue_push(io->cola_bloqueados, bloqueado);
            pthread_mutex_unlock(&mutex_diccionario_io);

            log_warning(logger, "[IO] Todas instancias ocupadas. PID %d en cola BLOCKED.", bloqueado->pid);

            if (!list_is_empty(exec) && !list_is_empty(cpus_conectadas)) {
                pthread_mutex_lock(&mutex_cpu_conectadas);  // ✅ PROTEJO acceso a CPU
                t_cpu_conectada* cpu = buscar_cpu_por_nombre(dispositivo_io->nombreCpu);

                if (cpu != NULL) {
                    // Busca el proceso correcto por PID
                    int index = -1;
                    t_proceso_en_new* pcb_a_exec = NULL;
                    for (int i = 0; i < list_size(exec); i++) {
                        t_proceso_en_new* cand = list_get(exec, i);
                        if (cand->pcb->pid == dispositivo_io->pid) {
                            index = i;
                            pcb_a_exec = cand;
                            break;
                        }
                    }

                    if (pcb_a_exec != NULL) {
                        cpu->disponible = true;
                        pthread_mutex_unlock(&mutex_cpu_conectadas); // ✅ Libero luego de marcar

                        invertir_lista(cpus_conectadas);
                        list_remove(exec, index);

                        pcb_a_exec->estado = BLOCKED;
                        pcb_a_exec->pcb->pc = dispositivo_io->pc;
                        int* contadorBlocked = dictionary_get(pcb_a_exec->pcb->mestado, "BLOCKED");
                        if (contadorBlocked) (*contadorBlocked)++;

                        t_temporal* tiempoExec = dictionary_get(pcb_a_exec->pcb->mtiempo, "EXEC");
                        if (tiempoExec) temporal_stop(tiempoExec);

                        pthread_mutex_lock(&mutex_cola_blocked);
                        list_add(blocked, pcb_a_exec);
                        pthread_mutex_unlock(&mutex_cola_blocked);

                        log_info(logger, "PID (%d) pasa de EXEC a BLOCKED PC %d", pcb_a_exec->pcb->pid, pcb_a_exec->pcb->pc);
                        log_info(logger, "PID (%d) - Bloqueado por IO: %s", pcb_a_exec->pcb->pid, dispositivo_io->nombre);


                        if (strcmp(cfg.algoritmoCortoPlazo, "FIFO") != 0) {
                            temporal_stop(pcb_a_exec->inicioRafaga);
                            int64_t milis = temporal_gettime(pcb_a_exec->inicioRafaga);
                            temporal_destroy(pcb_a_exec->inicioRafaga);
                            pcb_a_exec->inicioRafaga = NULL;
                            pcb_a_exec->estimacionRafaga = cfg.alfa * (double)milis + (1 - cfg.alfa) * pcb_a_exec->estimacionRafaga;
                            pcb_a_exec->tiempoRestante = pcb_a_exec->estimacionRafaga;
                        }

                        pthread_mutex_lock(&mutex_pid_susBloqueo);
                        pid_susBloqueo = pcb_a_exec->pcb->pid;
                        pthread_mutex_unlock(&mutex_pid_susBloqueo);
                        t_temporal* tiempoBlocked = dictionary_get(pcb_a_exec->pcb->mtiempo, "BLOCKED");
                        if (tiempoBlocked) temporal_resume(tiempoBlocked);

                        pcb_a_exec->timerBlocked = temporal_create();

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
                       
                    } else {
                        pthread_mutex_unlock(&mutex_cpu_conectadas); // ✅ No lo encontré: igual libero
                    }
                     
                } else {
                    pthread_mutex_unlock(&mutex_cpu_conectadas); // ✅ No se encontró CPU: libero igual
                }
            }

            pthread_mutex_unlock(&mutex_syscall_desalojo);
            sem_post(&sem_exit);
            sem_post(&sem_procesos_en_ready);
        }
    } else {
        log_error(logger, "[IO] No hay procesos en EXEC");
    }
}



void procesar_syscall_dump_memory(t_log* logger, t_package_syscall_exit* syscallDump){
    t_proceso_en_new* pcb_a_block = NULL;
    if(!list_is_empty(exec)){
        pthread_mutex_lock(&mutex_cpu_conectadas);
        if(!list_is_empty (cpus_conectadas)){
            pthread_mutex_unlock(&mutex_cpu_conectadas);
            t_cpu_conectada* cpu = buscar_cpu_por_nombre(syscallDump->nombre);
            if(cpu != NULL){
                
                for (int i = 0; i < list_size(exec); i++) {
                    t_proceso_en_new* cand = list_get(exec, i);
                    if (cand->pcb->pid == syscallDump->pid) {
                        pcb_a_block = cand;
                        break;
                    }
                }
                if(pcb_a_block->pcb->pid == syscallDump->pid){
                    cpu->disponible = true;

                    for (int i = 0; i < list_size(exec); i++) {
                        t_proceso_en_new* cand = list_get(exec, i);
                        if (cand->pcb->pid == syscallDump->pid) {
                            pcb_a_block = list_remove(exec, i);
                            break;
                        }
                    }
                    

                    int* contadorBlocked = dictionary_get(pcb_a_block->pcb->mestado, "BLOCKED");
                    if (contadorBlocked) (*contadorBlocked)++;

                    t_temporal* tiempoExec = dictionary_get(pcb_a_block->pcb->mtiempo, "EXEC");
                    if (tiempoExec) temporal_stop(tiempoExec);

                    pcb_a_block->estado = BLOCKED;
                    pcb_a_block->pcb->pc = syscallDump->pc;


                    log_info(logger, "PID (%d) pasa de EXEC a BLOCKED", pcb_a_block->pcb->pid);


                    if (strcmp(cfg.algoritmoCortoPlazo, "FIFO") != 0){
                        temporal_stop (pcb_a_block->inicioRafaga);
                        int64_t milisegundos = 	temporal_gettime(pcb_a_block->inicioRafaga);
                        temporal_destroy(pcb_a_block->inicioRafaga);
                        pcb_a_block->inicioRafaga = NULL;

                        pcb_a_block->estimacionRafaga = cfg.alfa * (double)milisegundos + (1 - cfg.alfa) * pcb_a_block->estimacionRafaga;
                        pcb_a_block->tiempoRestante = pcb_a_block->estimacionRafaga;

                    }

                    pthread_mutex_lock(&mutex_cola_blocked);
                    list_add(blocked, pcb_a_block);
                    pthread_mutex_unlock(&mutex_cola_blocked);
                    
                    pthread_mutex_lock(&mutex_pid_susBloqueo);
                    pid_susBloqueo = pcb_a_block->pcb->pid;
                    pthread_mutex_unlock(&mutex_pid_susBloqueo);
                    t_temporal* tiempoBlocked = dictionary_get(pcb_a_block->pcb->mtiempo, "BLOCKED");
                    if (tiempoBlocked) temporal_resume(tiempoBlocked);
                    pcb_a_block->timerBlocked = temporal_create();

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


                    pthread_mutex_lock(&mutex_pid_dump);
                    pid_dump = pcb_a_block->pcb->pid;
                    pthread_mutex_unlock(&mutex_pid_dump);

                    pthread_mutex_lock(&mutex_espacio_memoria);
                    enviar_paquete_dump(socketMemoriaSyscall, pcb_a_block->pcb->pid);

                    t_args_planificador_corto* datos = malloc(sizeof(t_args_planificador_corto));
                    if (datos == NULL) {
                        log_error(logger, "malloc");
                    exit(EXIT_FAILURE);
                    }
                    datos->logger = logger;
                    datos->socket = -1;
                    pthread_t hilo_monitoreo;

                    if (pthread_create(&hilo_monitoreo, NULL, termina_dump, (void*) datos) != 0) {
                        perror("Error al crear hilo del planificador de Mediano Plazo");
                        exit(EXIT_FAILURE);
                    }
                    pthread_detach(hilo_monitoreo);

                    t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                    if (!paquete) {
                        log_error(logger, "Fallo al recibir paquete");
                    }

                    pthread_mutex_unlock(&mutex_espacio_memoria);


                    if(esperar_ok(paquete, logger)){
                        sem_post(&sem_dumpTerminada);
                    }
                    else{
                        procesar_syscall_blocked(logger, syscallDump);
                    }

                }
            }

        }
        
    }
    sem_post(&sem_exit);
    sem_post(&sem_procesos_en_new);
    sem_post(&sem_procesos_en_suspReady);
    sem_post(&sem_procesos_en_ready);
}

void procesar_syscall_exit(t_log* logger, t_package_syscall_exit* syscallExit){
    t_proceso_en_new* pcb_a_exec = NULL;
    pthread_mutex_lock(&mutex_a_exit); 
    pthread_mutex_lock(&mutex_cola_exec);
    
    
    if(!list_is_empty(exec)){
        pthread_mutex_lock(&mutex_cpu_conectadas);
        if(!list_is_empty (cpus_conectadas)){
            t_cpu_conectada* cpu = buscar_cpu_por_nombre(syscallExit->nombre);
            if(cpu != NULL){

                for (int i = 0; i < list_size(exec); i++) {
                    t_proceso_en_new* cand = list_get(exec, i);
                    if (cand->pcb->pid == syscallExit->pid) {
                        pcb_a_exec = cand;
                        break;
                    }
                }
                if(pcb_a_exec->pcb->pid == syscallExit->pid){
                    cpu->disponible = true;

                    for (int i = 0; i < list_size(exec); i++) {
                        t_proceso_en_new* cand = list_get(exec, i);
                        if (cand->pcb->pid == syscallExit->pid) {
                            pcb_a_exec= list_remove(exec, i);
                            break;
                        }
                    }
                    pcb_a_exec->estado = EXIT;
                    

                    log_info(logger, "PID (%d) pasa de EXEC a EXIT", pcb_a_exec->pcb->pid);
                    
                    t_temporal* tiempoExec = dictionary_get(pcb_a_exec->pcb->mtiempo, "EXEC");
                    if (tiempoExec) temporal_stop (tiempoExec);
                    pthread_mutex_lock(&mutex_espacio_memoria);
                    enviar_paquete_exit(socketMemoriaSyscall, pcb_a_exec->pcb->pid);
                    t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                    if (!paquete) {
                        log_error(logger, "Fallo al recibir paquete");
                    }
                    

                    pthread_mutex_lock(&mutex_esperar_ok);
                    bool ok = esperar_ok(paquete,logger);
                    pthread_mutex_unlock(&mutex_esperar_ok);
                    pthread_mutex_unlock(&mutex_espacio_memoria);

                    if(ok){
                        imprimir_mestado(pcb_a_exec->pcb, logger);
                        pthread_mutex_lock(&mutex_liberar_proceso);       
                        destruir_proceso_en_new(pcb_a_exec);
                        pthread_mutex_unlock(&mutex_liberar_proceso);
                        // pthread_mutex_lock(&mutex_espacio_memoria);
                        // espacioMemoria = solicitar_espacio_disponible (logger);
                        // pthread_mutex_unlock(&mutex_espacio_memoria);
                        // log_error(logger, "Espacio en memoria despues del exit syscall %d", espacioMemoria);
                    }
                }
            }
        }
        pthread_mutex_unlock(&mutex_cpu_conectadas);
    }
    pthread_mutex_unlock(&mutex_cola_exec);
    pthread_mutex_unlock(&mutex_a_exit); 
    sem_post(&sem_exit);
    sem_post(&sem_procesos_en_new);
    sem_post(&sem_procesos_en_suspReady);
    sem_post(&sem_procesos_en_ready);
}

void procesar_syscall_blocked(t_log* logger, t_package_syscall_exit* syscallExit){
    t_proceso_en_new* pcb_a_exec = NULL;
    pthread_mutex_lock(&mutex_cola_blocked);
    bool is_empty_blocked = list_is_empty(blocked);
    pthread_mutex_unlock(&mutex_cola_blocked);

    pthread_mutex_lock(&mutex_a_exit); 
    if(!is_empty_blocked){
        pthread_mutex_lock(&mutex_cpu_conectadas);
        if(!list_is_empty (cpus_conectadas)){
            t_cpu_conectada* cpu = buscar_cpu_por_nombre(syscallExit->nombre);
            if(cpu != NULL){
                

                for (int i = 0; i < list_size(blocked); i++) {
                    pthread_mutex_lock(&mutex_cola_blocked);
                    t_proceso_en_new* cand = list_get(blocked, i);
                    pthread_mutex_unlock(&mutex_cola_blocked);
                    if (cand->pcb->pid == syscallExit->pid) {
                        pcb_a_exec = cand;
                        break;
                    }
                }
                if(pcb_a_exec->pcb->pid == syscallExit->pid){
                    cpu->disponible = true;

                    for (int i = 0; i < list_size(blocked); i++) {
                        pthread_mutex_lock(&mutex_cola_blocked);
                        t_proceso_en_new* cand = list_get(blocked, i);
                        pthread_mutex_unlock(&mutex_cola_blocked);
                        if (cand->pcb->pid == syscallExit->pid) {
                            pthread_mutex_lock(&mutex_cola_blocked);
                            pcb_a_exec= list_remove(blocked, i);
                            pthread_mutex_unlock(&mutex_cola_blocked);
                            break;
                        }
                    }
                    pcb_a_exec->estado = EXIT;
                    log_info(logger, "PID (%d) pasa de BLOCKED a EXIT", pcb_a_exec->pcb->pid);
                    t_temporal* tiempoExec = dictionary_get(pcb_a_exec->pcb->mtiempo, "BLOCKED");
                    if (tiempoExec) temporal_stop (tiempoExec);
                    pthread_mutex_lock(&mutex_espacio_memoria);
                    enviar_paquete_exit(socketMemoriaSyscall, pcb_a_exec->pcb->pid);
                    t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                    if (!paquete) {
                        log_error(logger, "Fallo al recibir paquete");
                    }
                    pthread_mutex_unlock(&mutex_espacio_memoria);

                    if(esperar_ok(paquete, logger)){
                        imprimir_mestado(pcb_a_exec->pcb, logger);
                        pthread_mutex_lock(&mutex_liberar_proceso);       
                        destruir_proceso_en_new(pcb_a_exec);
                        pthread_mutex_unlock(&mutex_liberar_proceso);
                    }
                }
            }
        }
        pthread_mutex_unlock(&mutex_cpu_conectadas);
    }
    pthread_mutex_unlock(&mutex_a_exit); 
    sem_post(&sem_exit);
    sem_post(&sem_procesos_en_new);
    sem_post(&sem_procesos_en_suspReady);
    sem_post(&sem_procesos_en_ready);
}



void procesar_syscall_init_proc(t_log* logger, char* archivo, uint32_t tamanio, int fd , t_package_syscall_init_proc* syscallInit){
    t_proceso_en_new* proceso = malloc(sizeof(t_proceso_en_new));
    proceso->estimacionRafaga = cfg.estimacionInicial;
    proceso->tiempoRestante = cfg.estimacionInicial;
    pthread_mutex_lock(&mutex_pid_procesos);
    pid_procesos++;
    pthread_mutex_unlock(&mutex_pid_procesos);
    proceso->pcb  = crear_pcb(pid_procesos);
    pthread_mutex_lock(&mutex_pid_llegada_new);
    proceso->ordenLlegadaNew = orden_llegada_new++;
    pthread_mutex_unlock(&mutex_pid_llegada_new);
    proceso->pathArchivo = strdup(archivo);
    proceso->tamanio = tamanio;
    proceso->timerBlocked = NULL;
    proceso->inicioRafaga = NULL;

    int* contadorNew = dictionary_get(proceso->pcb->mestado, "NEW");
    if (contadorNew) (*contadorNew)++; 

    pthread_mutex_lock(&mutex_cola_new);
    list_add(new, proceso);
    pthread_mutex_unlock(&mutex_cola_new);
    sem_post(&sem_procesos_en_new);
    sem_post(&sem_procesos_en_suspReady);
    
    log_info(logger, "PID (%d) creado y enviado a NEW", proceso->pcb->pid);

    
    if (!list_is_empty(exec)) {
        usleep(500000);
        int size = list_size(exec); // Mejor, para que no cambie durante el for
        for (int i = 0; i < size; i++) {
            t_proceso_en_new* pcb_a_exec = list_get(exec, i);
            if (pcb_a_exec->pcb->pid == syscallInit->pid) {
                pcb_a_exec->pcb->pc = syscallInit->pc;
                enviar_handshake_kernel_cpu(fd, pcb_a_exec->pcb, HANDSHAKE, logger);
            }
        }
    }

}

const char* syscall_recibida(int modulo) {
    switch (modulo) {
        case CPU: return "CPU";
        case KERNEL: return "KERNEL";
        case INIT_IO: return "IO";
        case INIT_PROC: return "INIT_PROC";
        case INIT_DUMP_MEMORY: return "DUMP_MEMORY";
        case INIT_EXIT: return "EXIT";
        default: return "DESCONOCIDO";
    }
}
