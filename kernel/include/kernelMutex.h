#ifndef KERNEL_MUTEX_H
#define KERNEL_MUTEX_H

#include <pthread.h>

// Mutex para lista de procesos en ejecución
extern pthread_mutex_t mutex_exec;

// Mutex para lista de procesos BLOCKED
extern pthread_mutex_t mutex_blocked;

extern pthread_mutex_t mutex_suspBlocked;

extern pthread_mutex_t mutex_handshake_io;

extern pthread_mutex_t mutex_handshake_io_procesar;

extern pthread_mutex_t mutex_syscall_desalojo;

extern pthread_mutex_t mutex_esperar_ok;

extern pthread_mutex_t mutex_esperar_ok_Memoria;

extern pthread_mutex_t mutex_espacio_memoria;

extern pthread_mutex_t mutex_planificador_corto;

extern pthread_mutex_t mutex_a_exit;

extern pthread_mutex_t mutex_liberar_proceso;


// Agrega otros mutex globales que uses...
// extern pthread_mutex_t mutex_XXX;

#endif