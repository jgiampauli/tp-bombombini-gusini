#ifndef UTILS_H_ 
#define UTILS_H_

#include<stdio.h>
#include<stdlib.h>
#include<sys/socket.h>
#include<signal.h>
#include<unistd.h>
#include<netdb.h>
#include<string.h>
#include<commons/log.h>
#include<commons/config.h>
#include<commons/string.h>
#include "utilsHandshake.h" 
 typedef enum {
    MENSAJE,
    PAQUETE,
    INICIARIO,
    PETICIONAIO,
    DESPERTOIO,
    HANDSHAKE,
    SOL_OPERACION,
    SOL_MOCK,
    INIT_PROC,
    INIT_IO,
    INIT_DUMP_MEMORY,
    INIT_EXIT,
    DESALOJO,
    ACCESO_A_PAGINA,
    RESPUESTA_MARCO,
    SOLICITAR_INSTRUCCION,
    INSTRUCCION_SOLICITADA,
    INTERRUPCION,
    DEVOLVER_PCB,
    DESTROY_PROC,
    OK, 
    ERROR_MEMORIA,
    SUSP,
    READ,
    WRITE,
    ERROR,
    DESUSPENDER_PROCESO
 }op_code;
 

int crear_conexion(char* ip, char* puerto);

int iniciar_servidor(char* puerto, t_log* logger);

int esperar_cliente(int socket_servidor);

t_buffer* crear_buffer_vacio(void);

bool esperar_ok(t_paquete* paquete, t_log* logger);

t_paquete* crear_paquete_instruccion(char* instruccion, uint8_t codigo_operacion);

void enviar_ok(int fd_cliente);

void enviar_error(int fd_cliente);


#endif 
