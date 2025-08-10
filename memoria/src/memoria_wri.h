#ifndef MEMORIA_WRI_H_
#define MEMORIA_WRI_H_

#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>


//static pthread_mutex_t memoria_mutex;

int iniciar_ram(int tamanio);
char* leer_memoria_usuario(uint32_t, uint32_t);
void escribir_memoria_usuario(uint32_t, char*, uint32_t);
void liberar_memoria_usuario(void);

#endif