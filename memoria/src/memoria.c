#include "memoria.h"

ConfigMemoria cfg;
t_log *logger;
static int socket_escucha;
static t_config *config;
// static t_dictionary* procesos_memoria = NULL;

int main(int argc, char *argv[])
{

    signal(SIGINT, signal_handler);

    config = crear_config();
    cfg = leer_config(config);
    logger = crear_logger(cfg.log_level);
    
    iniciar_memoria_bitarray(cfg.tam_memoria, cfg.tam_pagina);
    socket_escucha = iniciar_servidor(cfg.puerto_escucha, logger);
    if (iniciar_ram(cfg.tam_memoria) < 0)
    {
        log_error(logger, "Error al iniciar el tamanio de la memoria");
    }
    iniciar_lista_procesos();
    if(iniciar_swap(cfg.path_swapfile,1024*1024*10)) {
        log_error(logger, "Error al crear archivo SWAP");
    }
    while (1)
    {
        int fd_cliente = accept(socket_escucha, NULL, NULL);
        t_datos_cliente* datos = malloc(sizeof(t_datos_cliente));
        datos->fd_cliente = fd_cliente;
        pthread_t nuevo_hilo;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_create(&nuevo_hilo, &attr, (void *)controlador_cliente, (void *)datos);
        pthread_attr_destroy(&attr);
    }
    return 0;
}


void controlador_cliente(void *args)
{
    t_datos_cliente* datos = (t_datos_cliente *)args;
    int fd_cliente = datos->fd_cliente;
    t_paquete *paquete = recibir_paquete(fd_cliente);

    if (!paquete)
    {
        log_error(logger, "Fallo al recibir paquete controlador");
        //exit(EXIT_FAILURE)
    }
    t_package *handshake = deserializar_nombre(paquete->buffer);

    int cod_op = paquete->codigo_operacion;
    uint8_t cod_mod = handshake->modulo;

    free(handshake->nombre);
    free(handshake);
    destruir_paquete(paquete);

    if (cod_op == HANDSHAKE)
    {
        if (cod_mod == KERNEL)
        {
            log_info(logger, "## Kernel Conectado - FD del socket: %d\n", fd_cliente);
            controlador_kernel(fd_cliente);
        }
        else
        {
            log_info(logger, "## CPU Conectada - FD del socket: %d\n", fd_cliente);
            t_buffer* buffer_protocolo = buffer_protocolo_cpu(cfg.entradas_por_tabla, cfg.tam_pagina, cfg.cantidad_niveles);
            t_paquete* paquete_protocolo = crear_paquete(HANDSHAKE, buffer_protocolo);
            enviar_paquete(fd_cliente, paquete_protocolo);
            destruir_paquete(paquete_protocolo);

            controlador_cpu(fd_cliente);
        }
    }
    else
    {
        log_error(logger, "Primero debe realizar un handshake para entablar comunicacion");
    }

    free(datos);
}

void controlador_kernel(int fd_cliente) {
    while(1){
        uint32_t memoria_disp= 0;
        t_paquete* paquete = recibir_paquete(fd_cliente);
        if (!paquete) {
            log_error(logger, "Fallo al recibir paquete kernel");
            //exit(EXIT_FAILURE);
            log_error(logger, "Cerrando fd de kernel... %d ", fd_cliente);
            close(fd_cliente);
            destruir_paquete(paquete);
            pthread_exit(NULL);
            return;
        }
        int cod_op = paquete->codigo_operacion;
        log_info(logger, "Código de operación recibido: %hhu", paquete->codigo_operacion);
        
        switch (cod_op) {
            case DESTROY_PROC:
            usleep(1000 * cfg.retardo_memoria);
            log_info(logger, "Kernel solicito la finalizacion del proceso");
             memoria_disp=espacio_disponible();
            log_error(logger, "Espacio disponible antes de destruir el proceso: %d", memoria_disp);
            uint32_t pid_proc_a_destruir = deserializar_syscall_dump_pid(paquete->buffer);
            t_proceso_mem* proceso_a_destruir = buscar_proceso_por_pid_mem(pid_proc_a_destruir);
            proceso_destroyer(proceso_a_destruir);
            enviar_ok(fd_cliente);
            memoria_disp=espacio_disponible();
            log_error(logger, "Espacio disponible despues de destruir el proceso: %d", memoria_disp);
            break;

            case INIT_DUMP_MEMORY:
            usleep(1000 * cfg.retardo_memoria);
            uint32_t pid_dump = deserializar_syscall_dump_pid(paquete->buffer);
            log_error(logger, "Kernel solicito un dump de memoria del pid: %d", pid_dump);
            t_proceso_mem* proceso_dump = buscar_proceso_por_pid_mem(pid_dump);
            int dump_err = dump_memoria_proceso_a_archivo(proceso_dump->tabla_paginas, pid_dump);
            if(!dump_err) {
                enviar_error(fd_cliente);
            }
            enviar_ok(fd_cliente);
            break;

            case SOL_MOCK:
                usleep(1000 * cfg.retardo_memoria);
                log_info(logger, "Kernel solicito el espacio disponible en memoria");
                
                memoria_disp=espacio_disponible();

                t_buffer* mem_disp_buffer = malloc(sizeof(t_buffer));
                if (!mem_disp_buffer) {
                    log_error(logger, "No se pudo asignar memoria para buffer");
                    return;
                }

                mem_disp_buffer->size = sizeof(uint32_t);
                mem_disp_buffer->stream = malloc(mem_disp_buffer->size);
                if (!mem_disp_buffer->stream) {
                    free(mem_disp_buffer);
                    log_error(logger, "No se pudo asignar memoria para stream");
                return;
                }

                memcpy(mem_disp_buffer->stream, &memoria_disp, sizeof(uint32_t));
                mem_disp_buffer->size=sizeof(uint32_t);
                t_paquete* mem_disp = crear_paquete(SOL_MOCK, mem_disp_buffer);
                
                
                enviar_paquete(fd_cliente, mem_disp);
                destruir_paquete(mem_disp);

                log_info(logger, "Fue enviado el espacio disponible a Kernel %d", memoria_disp);
            break;

            case INIT_PROC:
            usleep(1000 * cfg.retardo_memoria);
            log_error(logger, "Entre");
            
            if(iniciar_proceso_en_memoria(paquete->buffer)){
                enviar_ok(fd_cliente);
            }else {
                enviar_error(fd_cliente);
            }
            break;

            case SUSP:
                usleep(1000 * cfg.retardo_memoria);

                uint32_t pid_susp = deserializar_syscall_dump_pid(paquete->buffer);
                log_info(logger, "Kernel solicito un susp de memoria del pid: %d", pid_susp);
                memoria_disp=espacio_disponible();
                log_error(logger, "Espacio disponible antes de suspender el proceso: %d", memoria_disp);
                t_proceso_mem* proceso_a_suspender = buscar_proceso_por_pid_mem(pid_susp);
                if(!proceso_a_suspender) {
                    log_error(logger, "No se encontro el proceso a suspender con PID: %d", pid_susp);
                    enviar_error(fd_cliente);
                    break;
                }
                if(suspender_proceso(proceso_a_suspender) <= 0) {
                    log_error(logger, "NO se pudo suspender el proceso con PID: %d", pid_susp);
                    enviar_error(fd_cliente);
                    break;
                }
                log_info(logger, "Se suspendio el proceso con PID: %d", pid_susp);
                aumentar_metrica(proceso_a_suspender->metricas, "BAJADAS_SWAP");
                enviar_ok(fd_cliente);
                memoria_disp=espacio_disponible();
                log_error(logger, "Espacio disponible despues de suspender el proceso: %d", memoria_disp);
                break;
            case DESUSPENDER_PROCESO: 
                usleep(1000 * cfg.retardo_memoria);

                uint32_t pid = deserializar_syscall_dump_pid(paquete->buffer);
                t_proceso_mem* proceso_a_desuspender = buscar_proceso_por_pid_mem(pid);
                log_info(logger, "## PID: %d - Memory Dump solicitado", pid);
                if(!proceso_a_desuspender) {
                    log_error(logger, "No se encontro el proceso a desuspender con PID: %d", pid);
                    enviar_error(fd_cliente);
                    break;
                }
                if(desuspender_proceso(proceso_a_desuspender) < 0) {
                    log_error(logger,"No se pudo desuspender proceso con PID [%d]", pid);
                    enviar_error(fd_cliente);
                    break;
                }
                log_info(logger, "Se desuspendio el proceso con PID: [%d]", pid);
                aumentar_metrica(proceso_a_desuspender->metricas, "SUBIDAS_MP");
                enviar_ok(fd_cliente);
                break;
            default:
            log_error(logger, "Kernel Operacion invalida :%d \n", cod_op);
            break;
        }
        destruir_paquete(paquete);
    }
}

void controlador_cpu(int fd_cliente) {
    while (1) {
        t_paquete* paquete = recibir_paquete(fd_cliente);
        if (!paquete) {
            log_error(logger, "Fallo al recibir paquete");
            //exit(EXIT_FAILURE);
            close(fd_cliente);
            destruir_paquete(paquete);
            pthread_exit(NULL);
        }

        int cod_op = paquete->codigo_operacion;

        switch (cod_op) {
            case ACCESO_A_PAGINA: {
                usleep(cfg.retardo_memoria * 1000);

                int frame;
                int pid;
                uint32_t niveles = cfg.cantidad_niveles;
                uint32_t entradas[niveles];
                int offset = 0;
                memcpy(&pid,paquete->buffer->stream + offset, sizeof(int));
                offset += sizeof(int);
                memcpy(entradas,paquete->buffer->stream + offset,sizeof(uint32_t)*niveles);
                char* indices_str = string_new();
                for (uint32_t i = 0; i < niveles; i++) {
                    char* indice_str = string_from_format("%s%u", i == 0 ? "" : ", ", entradas[i]);
                    string_append(&indices_str, indice_str);
                    free(indice_str);
                }

                log_info(logger, "ACCESO_A_PAGINA | PID=%d | Índices=[%s]", pid, indices_str);
                free(indices_str);
                
                
                t_tabla_pagina* raiz = tabla_principal_de_pid(pid);
                // if (!raiz) {
                //     log_error(logger, "PID %d sin tabla de páginas", pid);
                //     //int err = -1;
                //     t_paquete* resp = crear_paquete_simple(RESPUESTA_MARCO, &frame, sizeof(int));
                //     enviar_paquete(fd_cliente, resp);
                //     destruir_paquete_resp(resp);
                // }

                    
                frame = buscar_marco(raiz, entradas, 0);
                log_info(logger, "PID %d -> Frame=%d", pid, frame);

                t_buffer* buffer_respuesta = malloc(sizeof(t_buffer));
                buffer_respuesta->size   = sizeof(int);
                buffer_respuesta->stream = malloc(buffer_respuesta->size);

                memcpy(buffer_respuesta->stream, &frame, buffer_respuesta->size);

                t_paquete* respuesta = crear_paquete(RESPUESTA_MARCO, buffer_respuesta);
                enviar_paquete(fd_cliente, respuesta);
                t_proceso_mem* proceso_a_acceder_tablas = buscar_proceso_por_pid_mem(pid);
                for (int i = 0; i < cfg.cantidad_niveles; i++)
                {
                    aumentar_metrica(proceso_a_acceder_tablas->metricas, "ACCESOS_TP");
                }
                

                destruir_paquete(respuesta);        
                break;
                }

            
            case SOLICITAR_INSTRUCCION:
                usleep(cfg.retardo_memoria * 1000);
                char* instruccion = buscar_instruccion(paquete->buffer);
                if (!instruccion) {
                    log_error(logger, "Instrucción no encontrada");
                } else {
                    t_paquete* paquete_instruccion = crear_paquete_instruccion(instruccion, INSTRUCCION_SOLICITADA);
                    if (!enviar_paquete(fd_cliente, paquete_instruccion) == 0) {
                        log_error(logger, "Fallo al enviar instrucción");
                    }
                    destruir_paquete(paquete_instruccion);
                }
                break;
            case READ: {
                usleep(cfg.retardo_memoria * 1000);

                uint32_t dir_fis, tam, pid;
                desearealizar_lectura(paquete->buffer, &pid, &dir_fis, &tam);
                log_info(logger, "## PID: %d - Lectura - Dir. Física: %d - Tamaño: %d",pid , dir_fis, tam);

                char* dato = leer_memoria_usuario(dir_fis, tam);
                if (dato == NULL) {
                    t_buffer* bufferNull = NULL;

                    t_paquete* resp = crear_paquete(ERROR,  bufferNull);

                    enviar_paquete(fd_cliente, resp);
                    destruir_paquete(resp);
                    log_error(logger, "Fallo al leer la memoria de usuario");
                    break;               
                }

                t_proceso_mem* proceso_lector = buscar_proceso_por_pid_mem(pid);
                t_buffer* buf_resp = crear_buffer_lectura(dato, tam);

                t_paquete* resp = crear_paquete(READ, buf_resp);
                enviar_paquete(fd_cliente, resp);

                aumentar_metrica(proceso_lector->metricas, "LECTURAS");

                destruir_paquete(resp);

                free(dato);              
                break;
            }
            case WRITE:
                usleep(cfg.retardo_memoria * 1000);
                uint32_t pid_escritura, direccion_fisica_escritura, tamanio_escritura;
                char* escritura = NULL;
                desearealizar_escritura(paquete->buffer, &pid_escritura, &direccion_fisica_escritura, &escritura, &tamanio_escritura);
                escribir_memoria_usuario(direccion_fisica_escritura, escritura, tamanio_escritura);
                log_info(logger, "## PID: %d - Escritura - Dir. Física: %d - Tamaño: %d",pid_escritura , direccion_fisica_escritura, tamanio_escritura);
                t_proceso_mem* proceso_escritor = buscar_proceso_por_pid_mem(pid_escritura);

                aumentar_metrica(proceso_escritor->metricas, "ESCRITURAS");
                if(!escritura) {
                    enviar_error(fd_cliente);
                    break;
                }
                enviar_ok(fd_cliente);
                free(escritura);
            break;
            default:
                log_error(logger, "Operación inválida recibida: %d", cod_op);
                break;
        }

        destruir_paquete(paquete);
    }
}

static void cerrar_programa(void) {
    if(config != NULL) {
        config_destroy(config);
        log_info(logger, "Config eliminado correctamente");
    }
    
    eliminar_lista_procesos();

    eliminar_memoria_bitarray();

    liberar_swap();

    liberar_memoria_usuario();

    if(logger != NULL) {
        log_info(logger, "Logger eliminado correctamente");
        log_destroy(logger);
    }
}

void signal_handler(int signal)
{
    if (signal == SIGINT) {
        log_info(logger, "Cerrando el programa correctamente...");
        cerrar_programa();

        if (socket_escucha != -1)
            close(socket_escucha);

        exit(EXIT_SUCCESS);
    }
}