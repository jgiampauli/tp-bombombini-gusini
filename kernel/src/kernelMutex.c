#include "kernelMutex.h"

// Inicialización real de los mutex
pthread_mutex_t mutex_exec = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_blocked = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_suspBlocked = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_handshake_io = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_handshake_io_procesar = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_syscall_desalojo = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_esperar_ok = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_esperar_ok_Memoria = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_espacio_memoria = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_planificador_corto = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_a_exit = PTHREAD_MUTEX_INITIALIZER;

pthread_mutex_t mutex_liberar_proceso = PTHREAD_MUTEX_INITIALIZER;


// pthread_mutex_t mutex_XXX = PTHREAD_MUTEX_INITIALIZER;