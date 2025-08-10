#include "kernelLargoPlazo.h"
#include "kernelMutex.h"

void* planificarLargoPlazo(void* args) {

    new = list_create();
    ready = list_create();
    suspReady = list_create();
    suspBlocked = list_create();
    blocked = list_create();
    exec = list_create();

    t_args_planificador* datos = (t_args_planificador*) args;
    int socket_memoria = datos->socket;
    t_log* logger = datos->logger;
    t_kernelConfig cfg = datos->cfg;

    socketMemoriaSyscall = socket_memoria;

    static t_args_pseudocodigo args_pseudocodigo;
    args_pseudocodigo.socket = datos->pseudocodigo.socket;
    args_pseudocodigo.pid = datos->pseudocodigo.pid;
    args_pseudocodigo.pathArchivo = datos->pseudocodigo.pathArchivo;
    args_pseudocodigo.tamanio = datos->pseudocodigo.tamanio;
    args_pseudocodigo.logger =  datos->pseudocodigo.logger;


    log_info(logger, "Planificador de largo plazo frenado");
    log_info(logger, "Presione ENTER para iniciar el planificador...");
    leerConsola(logger);

    t_proceso_en_new* proceso = malloc(sizeof(t_proceso_en_new));

    proceso->pcb = crear_pcb(0);
    pthread_mutex_lock(&mutex_pid_llegada_new);
    proceso->ordenLlegadaNew = orden_llegada_new++;
    pthread_mutex_unlock(&mutex_pid_llegada_new);
    proceso->estimacionRafaga = cfg.estimacionInicial;
    proceso->tiempoRestante = cfg.estimacionInicial;
    proceso->timerBlocked = NULL;
    proceso->inicioRafaga = NULL;

    proceso->pathArchivo = strdup(args_pseudocodigo.pathArchivo);
    proceso->tamanio = args_pseudocodigo.tamanio;
    int* contadorNew = dictionary_get(proceso->pcb->mestado, "NEW");
    if (contadorNew) (*contadorNew)++;

    t_temporal* tiempoNew = dictionary_get(proceso->pcb->mtiempo, "NEW");
    if (tiempoNew) 	temporal_resume (tiempoNew); 

    log_info(logger, "## PID (%d) Se crea el proceso - Estado: NEW", proceso->pcb->pid);
    proceso->estado = NEW;

    pthread_mutex_lock(&mutex_cola_new);
    list_add(new, proceso);
    pthread_mutex_unlock(&mutex_cola_new);

    if (!dictionary_has_key(proceso->pcb->mestado, "NEW")) {
        log_error(logger, "Error: no existe la clave 'NEW' en el dictionary de mestado");
    }
    
    do {     

        if (strcmp(cfg.algoritmoIngresoReady, "FIFO") == 0) {
            largoPlazoFifo(logger, cfg);
        }
        else if (strcmp(cfg.algoritmoIngresoReady, "PMCP") == 0) {
            masChicoPrimero(logger, cfg);
        }
        else{
            log_error(logger, "Algoritmo %s, no valido", cfg.algoritmoCortoPlazo);
        }
        sem_wait(&sem_procesos_en_new);
        sem_wait(&sem_procesos_en_suspReady);
    }while(1);
    
    return NULL;
}

void* planificarCortoPlazo(void* args) {
    t_args_planificador_corto* datos = (t_args_planificador_corto*) args;
    //int socket_memoria = datos->socket;
    t_log* logger = datos->logger;
    t_kernelConfig cfg = datos->cfg;

    do{
        sem_wait(&sem_procesos_en_ready);
        if (strcmp(cfg.algoritmoCortoPlazo, "FIFO") == 0) {
            cortoPlazoFifo(logger);
        }
        else if (strcmp(cfg.algoritmoCortoPlazo, "SJF") == 0) {
            SJF_sin_desalojo(logger, cfg);
        }
        else if (strcmp(cfg.algoritmoCortoPlazo, "SRT") == 0) {
            pthread_mutex_lock(&mutex_planificador_corto);
            SJF_con_desalojo(logger, cfg);
            pthread_mutex_unlock(&mutex_planificador_corto);
        }
        else{
            log_error(logger, "Algoritmo %s, no valido", cfg.algoritmoCortoPlazo);
        }
    }while(1);

    return NULL;
}


// void* planificarMedianoPlazo(void* args){

//     t_args_planificador_corto* datos = (t_args_planificador_corto*) args;
//     //int socket_memoria = datos->socket;
//     t_log* logger = datos->logger;
//     t_kernelConfig cfg = datos->cfg;
//     log_info(logger, "Planificador de mediano plazo");

//     log_info(logger, "Timer: %d", cfg.tiempoSuspension);

//     do{
//         sem_wait(&sem_procesos_en_blocked);
        

//         pthread_t hilo_monitoreo;

//         if (pthread_create(&hilo_monitoreo, NULL, tiempoBloqueado, (void*) datos) != 0) {
//             perror("Error al crear hilo del planificador de Mediano Plazo");
//             exit(EXIT_FAILURE);
//         }
//         pthread_detach(hilo_monitoreo);
//         sem_post(&sem_bloqueado);

//     }while(1);

//     return NULL;
// }

void* planificarMedianoPlazo(void* args) {
    t_args_planificador_corto* datos = (t_args_planificador_corto*) args;
    t_log* logger = datos->logger;
    t_kernelConfig cfg = datos->cfg;
    bool ok = true;

    log_info(logger, "Planificador de mediano plazo iniciado (con timers)");

    while (1) {
        // struct timespec ts;
        // clock_gettime(CLOCK_REALTIME, &ts);
        // ts.tv_sec += 0;
        // ts.tv_nsec += 100 * 1000000; // 100 ms

        // sem_timedwait(&sem_procesos_en_blocked, &ts);
        sem_wait(&sem_procesos_en_blocked);
        usleep(cfg.tiempoSuspension * 1000);

        pthread_mutex_lock(&mutex_cola_blocked);

        if (list_is_empty(blocked)) {
            pthread_mutex_unlock(&mutex_cola_blocked);
            break;
        }
        for (int i = 0; i < list_size(blocked); i++) {
            t_proceso_en_new* proceso = list_get(blocked, i);
            if (!proceso) continue;

            // Chequeo timer bloqueado:
            if (proceso->timerBlocked && temporal_gettime(proceso->timerBlocked) >= cfg.tiempoSuspension) {
                if (proceso != NULL && proceso->estado == BLOCKED) {
                    if (proceso->pcb && proceso->pcb->mtiempo) {
                        t_temporal* tiempoBlocked = dictionary_get(proceso->pcb->mtiempo, "BLOCKED");
                        if (tiempoBlocked) temporal_stop(tiempoBlocked);
                    }
                    if(proceso->tamanio != 0){
                        pthread_mutex_lock(&mutex_espacio_memoria);
                        enviar_paquete_susp(socketMemoriaSyscall, proceso->pcb->pid);
                        
                        t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                        if (!paquete) {
                            log_error(logger, "Fallo al recibir paquete");
                            pthread_mutex_unlock(&mutex_a_exit);
                            return NULL;
                        }
                        pthread_mutex_unlock(&mutex_espacio_memoria);
                        pthread_mutex_lock(&mutex_esperar_ok);
                        ok = esperar_ok(paquete,logger);
                        pthread_mutex_unlock(&mutex_esperar_ok);
                    }
                    if(ok){

                        if (list_remove_element(blocked, proceso)) {



                            if (proceso->pcb && proceso->pcb->mtiempo) {
                                t_temporal* tiempoSuspBlocked = dictionary_get(proceso->pcb->mtiempo, "SUSP_BLOCKED");
                                if (tiempoSuspBlocked) temporal_resume(tiempoSuspBlocked);
                            }

                            if (proceso->pcb && proceso->pcb->mestado) {
                                int* contadorSusBlocked = dictionary_get(proceso->pcb->mestado, "SUSP_BLOCKED");
                                if (contadorSusBlocked) (*contadorSusBlocked)++;
                            }

                            log_info(logger, "Proceso %d pasa de BLOCKED a SUSP_BLOCKED", proceso->pcb->pid);
                            proceso->estado = SUSP_BLOCKED;

                            if(proceso->timerBlocked){
                                temporal_destroy(proceso->timerBlocked);
                                proceso->timerBlocked = NULL;
                            }

                            pthread_mutex_lock(&mutex_cola_suspBlocked);
                            list_add(suspBlocked, proceso);
                            pthread_mutex_unlock(&mutex_cola_suspBlocked);
                    }
                    else{
                        log_error(logger, "No se pudo suspender el proceso PID (%d)", proceso->pcb->pid);
                    }

                        sem_post(&sem_procesos_en_new);
                        sem_post(&sem_procesos_en_suspReady);
                    } 
                }
            }
        }
        pthread_mutex_unlock(&mutex_cola_blocked);

        break;
    }
    log_info(logger, "Cierro hilo iniciado (con timers)");
    return NULL;
}

bool tiene_pid(void* elem) {
    t_proceso_en_new* proceso = (t_proceso_en_new*) elem;
    return proceso->pcb->pid == pid_susBloqueo;
}

bool tiene_pid_io(void* elem) {
    t_proceso_en_new* proceso = (t_proceso_en_new*) elem;
    return proceso->pcb->pid == pid_bloqueo;
}

bool tiene_pid_dump(void* elem) {
    t_proceso_en_new* proceso = (t_proceso_en_new*) elem;
    return proceso->pcb->pid == pid_dump;
}

void* tiempoBloqueado(void* args){
    t_args_planificador_corto* datos = (t_args_planificador_corto*) args;
    t_log* logger = datos->logger;
    t_kernelConfig cfg = datos->cfg;
    bool ok = true;
    bool estado = true;
    while (estado) {
        sem_wait(&sem_bloqueado);

        pthread_mutex_lock(&mutex_cola_blocked);

        if (!list_is_empty(blocked)) {
            t_proceso_en_new* proceso = list_find(blocked, tiene_pid);

            // Lo desbloqueo antes por si el proceso ya no está.
            pthread_mutex_unlock(&mutex_cola_blocked);
            if (proceso == NULL || proceso->pcb == NULL) {
                log_warning(logger, "No se encontró proceso válido con el PID esperado en BLOCKED");
                continue;
            }
            
            usleep(cfg.tiempoSuspension * 1000);
            
            pthread_mutex_lock(&mutex_a_exit);
            if (proceso != NULL && proceso->estado == BLOCKED) {
                if(proceso->tamanio != 0){

                    if (proceso->pcb && proceso->pcb->mtiempo) {
                        t_temporal* tiempoBlocked = dictionary_get(proceso->pcb->mtiempo, "BLOCKED");
                        if (tiempoBlocked) temporal_stop(tiempoBlocked);
                    }

                    pthread_mutex_lock(&mutex_espacio_memoria);
                    enviar_paquete_susp(socketMemoriaSyscall, proceso->pcb->pid);
                    
                    t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                    if (!paquete) {
                        log_error(logger, "Fallo al recibir paquete");
                        pthread_mutex_unlock(&mutex_a_exit);
                        return NULL;
                    }
                    pthread_mutex_unlock(&mutex_espacio_memoria);
                    pthread_mutex_lock(&mutex_esperar_ok);
                    ok = esperar_ok(paquete,logger);
                    pthread_mutex_unlock(&mutex_esperar_ok);
                }
                if(ok){
                    pthread_mutex_lock(&mutex_cola_blocked);
                    if (list_remove_element(blocked, proceso)) {
                        pthread_mutex_unlock(&mutex_cola_blocked);

                        if (proceso->pcb && proceso->pcb->mtiempo) {
                            t_temporal* tiempoSuspBlocked = dictionary_get(proceso->pcb->mtiempo, "SUSP_BLOCKED");
                            if (tiempoSuspBlocked) temporal_resume(tiempoSuspBlocked);
                        }

                        if (proceso->pcb && proceso->pcb->mestado) {
                            int* contadorSusBlocked = dictionary_get(proceso->pcb->mestado, "SUSP_BLOCKED");
                            if (contadorSusBlocked) (*contadorSusBlocked)++;
                        }

                        log_info(logger, "Proceso %d pasa de BLOCKED a SUSP_BLOCKED", proceso->pcb->pid);
                        proceso->estado = SUSP_BLOCKED;

                        if(proceso->timerBlocked){
                            temporal_destroy(proceso->timerBlocked);
                            proceso->timerBlocked = NULL;
                        }

                        pthread_mutex_lock(&mutex_cola_suspBlocked);
                        list_add(suspBlocked, proceso);
                        pthread_mutex_unlock(&mutex_cola_suspBlocked);
                }
                else{
                    log_error(logger, "No se pudo suspender el proceso PID (%d)", proceso->pcb->pid);
                    pthread_mutex_unlock(&mutex_cola_blocked); // si no se pudo remover
                }

                    sem_post(&sem_procesos_en_new);
                    sem_post(&sem_procesos_en_suspReady);
                } 
            }else{
                log_error(logger, "Voy a cerrar hilo");
                estado = false;
                pthread_mutex_unlock(&mutex_a_exit);
                break;
            }
            pthread_mutex_unlock(&mutex_a_exit);        
        } else {
            pthread_mutex_unlock(&mutex_cola_blocked);
        }
    }
    log_error(logger, "sali del hilo");
    return NULL;
}


void* termina_IO(void* args){
    t_args_planificador_corto* datos = (t_args_planificador_corto*) args;
    //int socket_memoria = datos->socket;
    t_log* logger = datos->logger;
    //t_kernelConfig cfg = datos->cfg;
    free(datos);

    while (1) {
        sem_wait(&sem_ioTerminada);
        proceso_blocked_ready( logger,tiene_pid_io);
        break;
 
    }
    return NULL;
}

void* termina_dump(void* args){
    t_args_planificador_corto* datos = (t_args_planificador_corto*) args;
    //int socket_memoria = datos->socket;
    t_log* logger = datos->logger;
    //t_kernelConfig cfg = datos->cfg;
    free(datos);

    while (1) {
        sem_wait(&sem_dumpTerminada);
        proceso_blocked_ready( logger,tiene_pid_dump);
        break;
 
    }
    return NULL;
}

void* enviar_handshake_kernel_cpu(int socket, t_pcb* pcb, uint8_t codigo,t_log* logger){
    t_paquete* paquete = crear_paquete_handshake_kernel_cpu(codigo, pcb->pid, pcb->pc);
    uint32_t bytes = 0;
    void* a_enviar = serializar_paquete_kernel_cpu(paquete, &bytes);

    //ssize_t enviados = send(socket, a_enviar, bytes, 0);
    send(socket, a_enviar, bytes, 0);
    destruir_paquete_kernel_cpu(paquete);
    free(a_enviar);

    return NULL;

}


void leerConsola(t_log* logger){
    char* leido;
	leido = readline(">> ");
	while(strcmp(leido, "") != 0){
		free(leido);
		leido = readline(">> ");
	}
	free(leido);
}


bool recibirMemoriaOK(t_log* logger, t_proceso_en_new* pcb) {
    // Enviar pseudocódigo con datos de creación a Memoria
    t_args_pseudocodigo args;
    args.socket = socketMemoriaSyscall;
    args.pid = pcb->pcb->pid;
    args.pathArchivo = pcb->pathArchivo;
    args.tamanio = pcb->tamanio;
    args.logger = logger;

    pthread_mutex_lock(&mutex_espacio_memoria);
    uint32_t espacioMemoria = solicitar_espacio_disponible (args.logger);
    if (espacioMemoria < args.tamanio){
        log_error(logger, "No hay espacio suficiente para inicializar el proceso PID (%d), tamanio disponible: %d, tamanio solicitado: %d",args.pid, espacioMemoria, args.tamanio);
        pthread_mutex_unlock(&mutex_espacio_memoria);
        return false;
    }

    log_info(logger, "Creacion de pid: %d",   args.tamanio);
    t_paquete* paquete = crear_paquete_handshake_pseudocodigo(
        args.pathArchivo, INIT_PROC, KERNEL, args.pid, args.tamanio
    );

    uint32_t bytes;
    void* stream = serializar_paquete(paquete, &bytes);
    send(args.socket, stream, bytes, 0);
    free(stream);
    destruir_paquete(paquete);

    // Recibir respuesta de Memoria
    paquete = recibir_paquete(args.socket);
    if (!paquete) {
        log_error(logger, "Fallo al recibir paquete");
        pthread_mutex_unlock(&mutex_espacio_memoria);
        return false;
    }

    pthread_mutex_lock(&mutex_esperar_ok);
    bool ok = esperar_ok(paquete,logger);
    pthread_mutex_unlock(&mutex_esperar_ok);
    pthread_mutex_unlock(&mutex_espacio_memoria);
    if(!ok){
        log_error(logger, "Error al pedir memoria");
    }


    return ok;
}

bool recibirMemoriaOkDesuspender(t_log* logger, t_proceso_en_new* pcb) {
    // Enviar pseudocódigo con datos de creación a Memoria
    t_args_pseudocodigo args;
    args.socket = socketMemoriaSyscall;
    args.pid = pcb->pcb->pid;
    args.pathArchivo = strdup(pcb->pathArchivo);
    args.tamanio = pcb->tamanio;
    args.logger = logger;

    pthread_mutex_lock(&mutex_espacio_memoria);
    uint32_t espacioMemoria = solicitar_espacio_disponible (args.logger);
    pthread_mutex_unlock(&mutex_espacio_memoria);
    if (espacioMemoria < args.tamanio){
        log_error(logger, "No hay espacio suficiente para desuspender el proceso PID (%d), tamanio disponible: %d, tamanio solicitado: %d",args.pid, espacioMemoria, args.tamanio);
        return false;
    }

    free(args.pathArchivo);

    return true;
}


void largoPlazoFifo(t_log* logger, t_kernelConfig cfg){
    bool noSalir = true; 
    bool ok = true;
    while(noSalir){
        if (!list_is_empty(suspReady)) {
            pthread_mutex_lock(&mutex_esperar_ok_Memoria);
            bool okMemoria = recibirMemoriaOkDesuspender(logger, list_get(suspReady, 0));
            pthread_mutex_unlock(&mutex_esperar_ok_Memoria);
            
            if (okMemoria){    
                t_proceso_en_new* pcb_a_ready = list_remove(suspReady, 0);
                if(pcb_a_ready->tamanio != 0){

                    pthread_mutex_lock(&mutex_espacio_memoria);
                    enviar_paquete_desusp(socketMemoriaSyscall, pcb_a_ready->pcb->pid);
                    t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                    if (!paquete) {
                        log_error(logger, "Fallo al recibir paquete");
                    }
                    pthread_mutex_unlock(&mutex_espacio_memoria);

                    pthread_mutex_lock(&mutex_esperar_ok);
                    ok = esperar_ok(paquete,logger);
                    pthread_mutex_unlock(&mutex_esperar_ok);
                }


                if(ok){

                    int* contadorReady = dictionary_get(pcb_a_ready->pcb->mestado, "READY");
                    if (contadorReady) (*contadorReady)++;

                    t_temporal* tiempoSuspReady= dictionary_get(pcb_a_ready->pcb->mtiempo, "SUSP_READY");
                    if (tiempoSuspReady) temporal_stop(tiempoSuspReady);

                    pcb_a_ready->estado = READY;

                    pthread_mutex_lock(&mutex_pid_llegada);
                    pcb_a_ready->ordenLlegada = orden_llegada++;
                    pthread_mutex_unlock(&mutex_pid_llegada);

                    pthread_mutex_lock(&mutex_cola_ready);
                    log_info(logger, "Proceso PID %d pasa de SUSP_READY a READY", pcb_a_ready->pcb->pid);
                    list_add(ready, pcb_a_ready);
                    pthread_mutex_unlock(&mutex_cola_ready);

                    t_temporal* tiempoReady = dictionary_get(pcb_a_ready->pcb->mtiempo, "READY");
                    if (tiempoReady) temporal_resume (tiempoReady);
                }
                else{
                    log_error(logger, "No se pudo desuspender el proceso PID (%d)", pcb_a_ready->pcb->pid);
                }
                sem_post(&sem_exit);
                sem_post(&sem_procesos_en_ready);
            }
            else{
                noSalir = false; 
            }
        }
        else if(!list_is_empty(new)) {
            if (recibirMemoriaOK(logger, list_get(new, 0))){
                
                t_proceso_en_new* pcb_a_ready = list_remove(new, 0);
                int* contadorReady = dictionary_get(pcb_a_ready->pcb->mestado, "READY");
                if (contadorReady) (*contadorReady)++;

                t_temporal* tiempoNew = dictionary_get(pcb_a_ready->pcb->mtiempo, "NEW");
                if (tiempoNew) temporal_stop(tiempoNew);

                pcb_a_ready->estado = READY;
                pcb_a_ready->estimacionRafaga = cfg.estimacionInicial;
                
                pthread_mutex_lock(&mutex_pid_llegada);
                pcb_a_ready->ordenLlegada = orden_llegada++;
                pthread_mutex_unlock(&mutex_pid_llegada);

                log_info(logger, "PID (%d) pasa de NEW a READY", pcb_a_ready->pcb->pid);
                list_add(ready, pcb_a_ready);
                
            

                t_temporal* tiempoReady = dictionary_get(pcb_a_ready->pcb->mtiempo, "READY");
                if (tiempoReady) temporal_resume (tiempoReady);
                
                sem_post(&sem_exit);
                sem_post(&sem_procesos_en_ready);
            }
            else{
                noSalir = false; 
            }
        }
        else{
            noSalir = false;
        }

    }
}

// Empiezan funciones para Planificador de largo plazo.
bool comparar_tamanio(void* a, void* b) {
    t_proceso_en_new* pa = (t_proceso_en_new*) a;
    t_proceso_en_new* pb = (t_proceso_en_new*) b;

    if (pa->tamanio  < pb->tamanio)
        return true;
    if (pa->tamanio  > pb->tamanio)
        return false;

    // Desempate: el que llegó primero (orden más bajo) va primero
    return pa->ordenLlegadaNew < pb->ordenLlegadaNew;
}

void masChicoPrimero(t_log* logger, t_kernelConfig cfg){
    bool ok  = true;
    bool noSalir = true; 
    while(noSalir){
        if (!list_is_empty(suspReady)) {

            pthread_mutex_lock(&mutex_cola_suspReady);
            list_sort(suspReady, comparar_tamanio);
            pthread_mutex_unlock(&mutex_cola_suspReady);
            
            pthread_mutex_lock(&mutex_esperar_ok_Memoria);
            bool okMemoria = recibirMemoriaOkDesuspender(logger, list_get(suspReady, 0));
            pthread_mutex_unlock(&mutex_esperar_ok_Memoria);
            
            if (okMemoria){    
                t_proceso_en_new* pcb_a_ready = list_remove(suspReady, 0);
                if(pcb_a_ready->tamanio != 0){

                    pthread_mutex_lock(&mutex_espacio_memoria);
                    enviar_paquete_desusp(socketMemoriaSyscall, pcb_a_ready->pcb->pid);
                    t_paquete* paquete = recibir_paquete(socketMemoriaSyscall);
                    if (!paquete) {
                        log_error(logger, "Fallo al recibir paquete");
                    }
                    pthread_mutex_unlock(&mutex_espacio_memoria);

                    pthread_mutex_lock(&mutex_esperar_ok);
                    ok = esperar_ok(paquete,logger);
                    pthread_mutex_unlock(&mutex_esperar_ok);
                }

                if(ok){

                    int* contadorReady = dictionary_get(pcb_a_ready->pcb->mestado, "READY");
                    if (contadorReady) (*contadorReady)++;

                    t_temporal* tiempoSuspReady= dictionary_get(pcb_a_ready->pcb->mtiempo, "SUSP_READY");
                    if (tiempoSuspReady) temporal_stop(tiempoSuspReady);

                    pcb_a_ready->estado = READY;

                    pthread_mutex_lock(&mutex_pid_llegada);
                    pcb_a_ready->ordenLlegada = orden_llegada++;
                    pthread_mutex_unlock(&mutex_pid_llegada);

                    pthread_mutex_lock(&mutex_cola_ready);
                    log_info(logger, "Proceso PID %d pasa de SUSP_READY a READY", pcb_a_ready->pcb->pid);
                    list_add(ready, pcb_a_ready);
                    pthread_mutex_unlock(&mutex_cola_ready);

                    t_temporal* tiempoReady = dictionary_get(pcb_a_ready->pcb->mtiempo, "READY");
                    if (tiempoReady) temporal_resume (tiempoReady);
                }
                else{
                    log_error(logger, "No se pudo desuspender el proceso PID (%d)", pcb_a_ready->pcb->pid);
                }
                sem_post(&sem_exit);
                sem_post(&sem_procesos_en_ready);
            }
            else{
                noSalir = false; 
            }
        }
        else if(!list_is_empty(new)) {
            pthread_mutex_lock(&mutex_cola_new);
            list_sort(new, comparar_tamanio);
            pthread_mutex_unlock(&mutex_cola_new);
            if (recibirMemoriaOK(logger, list_get(new, 0))){
                
                t_proceso_en_new* pcb_a_ready = list_remove(new, 0);
                int* contadorReady = dictionary_get(pcb_a_ready->pcb->mestado, "READY");
                if (contadorReady) (*contadorReady)++;

                t_temporal* tiempoNew = dictionary_get(pcb_a_ready->pcb->mtiempo, "NEW");
                if (tiempoNew) temporal_stop(tiempoNew);

                pcb_a_ready->estado = READY;
                pcb_a_ready->estimacionRafaga = cfg.estimacionInicial;
                
                pthread_mutex_lock(&mutex_pid_llegada);
                pcb_a_ready->ordenLlegada = orden_llegada++;
                pthread_mutex_unlock(&mutex_pid_llegada);

                log_info(logger, "PID (%d) pasa de NEW a READY", pcb_a_ready->pcb->pid);
                list_add(ready, pcb_a_ready);
                
            

                t_temporal* tiempoReady = dictionary_get(pcb_a_ready->pcb->mtiempo, "READY");
                if (tiempoReady) temporal_resume (tiempoReady);

                sem_post(&sem_exit);
                sem_post(&sem_procesos_en_ready);
            }
            else{
                noSalir = false; 
            }
        }
        else{
            noSalir = false;
        }

    }
}

//Terminan

//Planificador de corto plazo
void cortoPlazoFifo(t_log* logger){
    bool disponible = false;
    t_cpu_conectada* cpu = NULL;

    if(!list_is_empty(ready)) {

        pthread_mutex_lock(&mutex_cpu_conectadas);
        for (int i = 0; i < list_size(cpus_conectadas); i++) {
            cpu = list_get(cpus_conectadas, i);
            if (cpu->disponible){
                cpu->disponible = false;
                disponible = true;
                break;
            }
            disponible = false;
        }
        pthread_mutex_unlock(&mutex_cpu_conectadas);

        if(disponible){
            t_proceso_en_new* pcb_a_exec = list_remove(ready, 0);
            cpu->proceso_ejecutando = pcb_a_exec->pcb;

            int* contadorExec = dictionary_get(pcb_a_exec->pcb->mestado, "EXEC");
            if (contadorExec) (*contadorExec)++;
            
            t_temporal* tiempoReady = dictionary_get(pcb_a_exec->pcb->mtiempo, "READY");
            if (tiempoReady) temporal_stop (tiempoReady);

            pcb_a_exec->estado = EXEC;
            pthread_mutex_lock(&mutex_cola_exec);
            log_info(logger, "PID (%d) pasa de READY a EXEC", pcb_a_exec->pcb->pid);
            list_add(exec, pcb_a_exec);
            pthread_mutex_unlock(&mutex_cola_exec);
            
            pthread_mutex_lock(&mutex_cpu_conectadas);

            if(!list_is_empty (cpus_conectadas)){
                enviar_handshake_kernel_cpu(cpu->fd_dispatch, pcb_a_exec->pcb, HANDSHAKE,logger);
            }
            pthread_mutex_unlock(&mutex_cpu_conectadas);

            t_temporal* tiempoExec = dictionary_get(pcb_a_exec->pcb->mtiempo, "EXEC");
            if (tiempoExec) temporal_resume (tiempoExec);

        
        }
        sem_wait(&sem_exit);
    }

}

bool comparador_estimacion(void* a, void* b) {
    t_proceso_en_new* pcb_a = (t_proceso_en_new*) a;
    t_proceso_en_new* pcb_b = (t_proceso_en_new*) b;

    if (pcb_a->estimacionRafaga < pcb_b->estimacionRafaga)
        return true;
    if (pcb_a->estimacionRafaga > pcb_b->estimacionRafaga)
        return false;

    // Desempate: el que llegó primero (orden más bajo) va primero
    return pcb_a->ordenLlegada < pcb_b->ordenLlegada;
}


bool comparador_tiempo_Restante(void* a, void* b) {
    t_proceso_en_new* pcb_a = (t_proceso_en_new*) a;
    t_proceso_en_new* pcb_b = (t_proceso_en_new*) b;

    if (pcb_a->tiempoRestante < pcb_b->tiempoRestante)
        return true;
    if (pcb_a->tiempoRestante > pcb_b->tiempoRestante)
        return false;


    return pcb_a->ordenLlegada < pcb_b->ordenLlegada;
}

void SJF_sin_desalojo(t_log* logger, t_kernelConfig cfg){
    bool disponible = false;
    t_cpu_conectada* cpu = NULL;
    if(!list_is_empty(ready)) {
        list_sort(ready, comparador_estimacion);
        pthread_mutex_lock(&mutex_cpu_conectadas);
        for (int i = 0; i < list_size(cpus_conectadas); i++) {
            cpu = list_get(cpus_conectadas, i);
            if (cpu->disponible){
                cpu->disponible = false;
                disponible = true;
                break;
            }
            disponible = false;
        }
        pthread_mutex_unlock(&mutex_cpu_conectadas);
        if(disponible){
            t_proceso_en_new* pcb_a_exec = list_remove(ready, 0);
            cpu->proceso_ejecutando = pcb_a_exec->pcb;
            int* contadorExec = dictionary_get(pcb_a_exec->pcb->mestado, "EXEC");
            if (contadorExec) (*contadorExec)++;

            t_temporal* tiempoReady = dictionary_get(pcb_a_exec->pcb->mtiempo, "READY");
            if (tiempoReady) temporal_stop (tiempoReady);

            pcb_a_exec->estado = EXEC;
            pcb_a_exec->inicioRafaga = temporal_create();
            pthread_mutex_lock(&mutex_cola_exec);
            log_info(logger, "PID (%d) pasa de READY a EXEC con una estimacion de %lf", pcb_a_exec->pcb->pid, pcb_a_exec->estimacionRafaga);
            log_info(logger, "PID (%d) pasa de READY a EXEC", pcb_a_exec->pcb->pid);
            list_add(exec, pcb_a_exec);
            pthread_mutex_unlock(&mutex_cola_exec);

            
            pthread_mutex_lock(&mutex_cpu_conectadas);
            if(!list_is_empty (cpus_conectadas)){
                enviar_handshake_kernel_cpu(cpu->fd_dispatch, pcb_a_exec->pcb, HANDSHAKE,logger);
            }
            pthread_mutex_unlock(&mutex_cpu_conectadas);

            t_temporal* tiempoExec = dictionary_get(pcb_a_exec->pcb->mtiempo, "EXEC");
            if (tiempoExec) temporal_resume (tiempoExec);

        
        }        
        sem_wait(&sem_exit);
    }

}

void SJF_con_desalojo(t_log* logger, t_kernelConfig cfg) {
    bool disponible = false;
    bool indice = false;
    int cpu_indice = 0;
    t_cpu_conectada* cpu = NULL;
    t_package_syscall_exit* syscallInterrupt = NULL;

    // Protejo acceso a la lista ready
    pthread_mutex_lock(&mutex_cola_ready);
    if (!list_is_empty(ready)) {
        list_sort(ready, comparador_tiempo_Restante);
        t_proceso_en_new* mejor_ready = list_get(ready, 0);
        pthread_mutex_unlock(&mutex_cola_ready);

        // Busco CPU libre
        pthread_mutex_lock(&mutex_cpu_conectadas);
        for (int i = 0; i < list_size(cpus_conectadas); i++) {
            t_cpu_conectada* c = list_get(cpus_conectadas, i);
            if (c->disponible) {
                c->disponible = false;
                disponible = true;
                cpu_indice = i;
                break;
            }
        }
        pthread_mutex_unlock(&mutex_cpu_conectadas);

        // Compruebo si hay algo en exec
        pthread_mutex_lock(&mutex_syscall_desalojo);
        bool hay_en_exec;
        pthread_mutex_lock(&mutex_cola_exec);
          hay_en_exec = !list_is_empty(exec);
        pthread_mutex_unlock(&mutex_cola_exec);



        if (!disponible && hay_en_exec) {
            pthread_mutex_lock(&mutex_cola_exec);
            t_proceso_en_new* en_exec = list_get(exec, 0);
            pthread_mutex_unlock(&mutex_cola_exec);

            log_info(logger, "Voy a comparar PID (%d) tiempo: %f vs PID (%d) tiempo: %f", en_exec->pcb->pid, en_exec->tiempoRestante, mejor_ready->pcb->pid, mejor_ready->tiempoRestante);
            if (en_exec->tiempoRestante > mejor_ready->tiempoRestante) {
                log_info(logger, "SRT: Desalojando PID %d por PID %d",
                         en_exec->pcb->pid, mejor_ready->pcb->pid);

                if (en_exec->estado == EXEC){        
                    // busco la cpu donde está ejecutando
                    pthread_mutex_lock(&mutex_cpu_conectadas);
                    for (int i = 0; i < list_size(cpus_conectadas); i++) {
                        cpu = list_get(cpus_conectadas, i);
                        if (cpu->proceso_ejecutando &&
                            cpu->proceso_ejecutando->pid == en_exec->pcb->pid) {
                            enviar_handshake_kernel_cpu(cpu->fd_interrupt,
                                                    en_exec->pcb,
                                                    DESALOJO, logger);

                            pthread_mutex_unlock(&mutex_cpu_conectadas);
                            indice = true;

                            while (1) {

                                t_paquete* paquete = recibir_paquete(cpu->fd_interrupt);
                                if (!paquete) {
                                    log_warning(logger,
                                                "CPU desconectada (fd %d)",
                                                cpu->fd_interrupt);
                                    break;
                                }

                                if (paquete->codigo_operacion == DEVOLVER_PCB) {
                                    syscallInterrupt =
                                    deserializar_sycall_exit(paquete->buffer);

                                    log_info(logger,
                                            "Interrupción confirmada: PCB PID %d devuelto con PC %d",
                                            syscallInterrupt->pid,
                                            syscallInterrupt->pc);

                                    // remuevo de exec
                                    pthread_mutex_lock(&mutex_cola_exec);
                                    en_exec = list_remove(exec, 0);
                                    pthread_mutex_unlock(&mutex_cola_exec);

                                    en_exec->estado = READY;
                                    en_exec->pcb->pc = syscallInterrupt->pc;
                                    int* contadorReady =
                                    dictionary_get(en_exec->pcb->mestado,
                                                    "READY");
                                    if (contadorReady) (*contadorReady)++;

                                    t_temporal* tiempoExec =
                                    dictionary_get(en_exec->pcb->mtiempo,
                                                    "EXEC");
                                    if (tiempoExec) temporal_stop(tiempoExec);

                                    uint64_t ejecutado =
                                    temporal_gettime(en_exec->inicioRafaga);
                                    temporal_destroy(en_exec->inicioRafaga);
                                    en_exec->inicioRafaga = NULL;

                                    if (ejecutado >= en_exec->estimacionRafaga) {
                                        en_exec->tiempoRestante = 0;
                                    } else {
                                        en_exec->tiempoRestante -= ejecutado;
                                    }

                                    pthread_mutex_lock(&mutex_pid_llegada);
                                    en_exec->ordenLlegada = orden_llegada++;
                                    pthread_mutex_unlock(&mutex_pid_llegada);

                                    // vuelvo a ready
                                    pthread_mutex_lock(&mutex_cola_ready);
                                    list_add(ready, en_exec);
                                    pthread_mutex_unlock(&mutex_cola_ready);

                                    log_info(logger,
                                            "PID (%d) pasa de EXEC a READY",
                                            en_exec->pcb->pid);
                                    t_temporal* tiempoReady =
                                    dictionary_get(en_exec->pcb->mtiempo,
                                                    "READY");
                                    if (tiempoReady) temporal_resume(tiempoReady);

                                    free(syscallInterrupt->nombre);
                                    free(syscallInterrupt);
                                    destruir_paquete(paquete);
                                    break;
                                }
                                destruir_paquete(paquete);
                            }
                            break;
                        }
                    }
                    if (!indice){
                        pthread_mutex_unlock(&mutex_cpu_conectadas);
                    }

                    // ahora asigno mejor_ready
                    pthread_mutex_lock(&mutex_cola_ready);
                    mejor_ready = list_remove(ready, 0);
                    pthread_mutex_unlock(&mutex_cola_ready);

                    mejor_ready->estado = EXEC;
                    int* contadorExec =
                    dictionary_get(mejor_ready->pcb->mestado, "EXEC");
                    if (contadorExec) (*contadorExec)++;

                    t_temporal* tiempoReady =
                    dictionary_get(mejor_ready->pcb->mtiempo, "READY");
                    if (tiempoReady) temporal_stop(tiempoReady);

                    pthread_mutex_lock(&mutex_cola_exec);
                    list_add(exec, mejor_ready);
                    pthread_mutex_unlock(&mutex_cola_exec);

                    log_info(logger, "PID (%d) pasa de READY a EXEC",
                            mejor_ready->pcb->pid);
                    t_temporal* tiempoExec =
                    dictionary_get(mejor_ready->pcb->mtiempo, "EXEC");
                    if (tiempoExec) temporal_stop(tiempoExec);

                    mejor_ready->tiempoRestante = mejor_ready->estimacionRafaga;
                    mejor_ready->inicioRafaga = temporal_create();

                    // asigno la cpu desalojada
                    cpu->proceso_ejecutando = mejor_ready->pcb;
                    enviar_handshake_kernel_cpu(cpu->fd_dispatch,
                                            mejor_ready->pcb,
                                            HANDSHAKE, logger);

                    pthread_mutex_unlock(&mutex_syscall_desalojo);
                    return;
                }else{
                    log_warning(logger, "No se desaloja porque el proceso PID (%d) no esta mas en ejecucion", en_exec->pcb->pid);
                    disponible = true;
                }
            }
        }
        pthread_mutex_unlock(&mutex_syscall_desalojo);
    } else {
        pthread_mutex_unlock(&mutex_syscall_desalojo);
        pthread_mutex_unlock(&mutex_cola_ready);
    }

    // si había CPU libre
    if (disponible) {
        pthread_mutex_lock(&mutex_cpu_conectadas);
        cpu = list_get(cpus_conectadas, cpu_indice);
        pthread_mutex_unlock(&mutex_cpu_conectadas);

        log_info(logger, "[CPU] Libre");
        pthread_mutex_lock(&mutex_cola_ready);
          t_proceso_en_new* a_ejecutar = list_remove(ready, 0);
        pthread_mutex_unlock(&mutex_cola_ready);

        log_info(logger, "PID (%d) con una estimacion de: %f", a_ejecutar->pcb->pid, a_ejecutar->tiempoRestante);

        // agrego a exec
        a_ejecutar->estado = EXEC;
        int* contadorExec =
          dictionary_get(a_ejecutar->pcb->mestado, "EXEC");
        if (contadorExec) (*contadorExec)++;
        t_temporal* tiempoReady =
          dictionary_get(a_ejecutar->pcb->mtiempo, "READY");
        if (tiempoReady) temporal_stop(tiempoReady);

        pthread_mutex_lock(&mutex_cola_exec);
          list_add(exec, a_ejecutar);
        pthread_mutex_unlock(&mutex_cola_exec);

        log_info(logger, "PID (%d) pasa de READY a EXEC",
                 a_ejecutar->pcb->pid);
        t_temporal* tiempoExec =
          dictionary_get(a_ejecutar->pcb->mtiempo, "EXEC");
        if (tiempoExec) temporal_resume(tiempoExec);

        a_ejecutar->tiempoRestante = a_ejecutar->estimacionRafaga;
        a_ejecutar->inicioRafaga = temporal_create();

        cpu->proceso_ejecutando = a_ejecutar->pcb;
        enviar_handshake_kernel_cpu(cpu->fd_dispatch,
                                   a_ejecutar->pcb,
                                   HANDSHAKE, logger);
    }
}



void proceso_blocked_ready(t_log* logger, bool (*criterio)(void*)){

    pthread_mutex_lock(&mutex_cola_blocked ); 
    t_proceso_en_new* proceso = list_find(blocked, criterio);

    if (proceso != NULL) {

        if (list_remove_element(blocked, proceso)) {
            
            t_temporal* tiempoBlocked= dictionary_get(proceso->pcb->mtiempo,  "BLOCKED");
            if (tiempoBlocked) temporal_stop(tiempoBlocked);

            if(proceso->timerBlocked){
                temporal_destroy(proceso->timerBlocked);
                proceso->timerBlocked = NULL;
            }

            log_info(logger, "Proceso %d pasa de BLOCKED a READY", proceso->pcb->pid);
            proceso->estado = READY;

            int* contadorReady = dictionary_get(proceso->pcb->mestado, "READY");
            if (contadorReady) (*contadorReady)++;

            t_temporal* tiempoReady = dictionary_get(proceso->pcb->mtiempo,  "READY");
            if (tiempoReady) temporal_resume(tiempoReady);

            pthread_mutex_lock(&mutex_pid_llegada);
            proceso->ordenLlegada = orden_llegada++;
            pthread_mutex_unlock(&mutex_pid_llegada);

            pthread_mutex_lock(&mutex_cola_ready);
            list_add(ready, proceso);
            pthread_mutex_unlock(&mutex_cola_ready);
            sem_post(&sem_exit);
            sem_post(&sem_procesos_en_ready);

        }
    }
    pthread_mutex_unlock(&mutex_cola_blocked ); 

    // Luego buscar en SUSP_BLOCKED
    pthread_mutex_lock(&mutex_cola_suspBlocked);
    proceso = list_find(suspBlocked, criterio);
    if (proceso != NULL) {
        if (list_remove_element(suspBlocked, proceso)) {
            t_temporal* tiempoBlocked= dictionary_get(proceso->pcb->mtiempo,  "SUSP_BLOCKED");
            if (tiempoBlocked) temporal_stop(tiempoBlocked);

            log_info(logger, "PID (%d) pasa de SUSP_BLOCKED a SUSP_READY", proceso->pcb->pid);
            proceso->estado = SUSP_READY;

            int* contadorSuspReady = dictionary_get(proceso->pcb->mestado, "SUSP_READY");
            if (contadorSuspReady) (*contadorSuspReady)++;

            t_temporal* tiempoSuspReady= dictionary_get(proceso->pcb->mtiempo,  "SUSP_READY");
            if (tiempoSuspReady) temporal_resume(tiempoSuspReady);

            pthread_mutex_lock(&mutex_cola_suspReady);
            list_add(suspReady, proceso);
            pthread_mutex_unlock(&mutex_cola_suspReady);
            
            if(list_is_empty(exec)){
                sem_post(&sem_procesos_en_new);
                sem_post(&sem_procesos_en_suspReady);
            }
            // sem_post(&sem_exit);
            // sem_post(&sem_procesos_en_ready);
        }
    }
    pthread_mutex_unlock(&mutex_cola_suspBlocked);
}

uint32_t solicitar_espacio_disponible(t_log* logger) {
    t_buffer* mem_disp_buffer = malloc(sizeof(t_buffer));
    mem_disp_buffer->size = sizeof(uint32_t);
    mem_disp_buffer->stream = malloc(mem_disp_buffer->size);
    memset(mem_disp_buffer->stream, 0, mem_disp_buffer->size);
    t_paquete* paquete = crear_paquete(SOL_MOCK, mem_disp_buffer);
    enviar_paquete(socketMemoriaSyscall, paquete);
    destruir_paquete(paquete);

    t_paquete* respuesta = recibir_paquete(socketMemoriaSyscall);
    if (!respuesta) {
        log_error(logger, "Fallo al recibir respuesta de Memoria");
        return 0;
    }

    if (respuesta->buffer->size < sizeof(uint32_t)) {
        log_error(logger, "Buffer inválido al recibir espacio disponible");
        destruir_paquete(respuesta);
        return 0;
    }

    uint32_t espacio_disponible = 0;
    memcpy(&espacio_disponible, respuesta->buffer->stream, sizeof(uint32_t));
    log_info(logger, "Espacio disponible recibido: %u", espacio_disponible);

    destruir_paquete(respuesta);


    return espacio_disponible;
}

