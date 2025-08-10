#include "memoria_wri.h"
#include "memoria.h"
#include <ctype.h>

static void* memoria_fisica;

static pthread_mutex_t MEMORIA_MUTEX;

int iniciar_ram(int tamanio) {
    pthread_mutex_init(&MEMORIA_MUTEX, 0);
    memoria_fisica = malloc(tamanio * sizeof(char));
    if(memoria_fisica == NULL){
        return -1;
    }
    return 0;
}

char* leer_memoria_usuario(uint32_t dir_fis, uint32_t tam){
    if (dir_fis + tam > cfg.tam_memoria) {
        log_error(logger, "Acceso fuera de memoria física (dir %u + size %u > %u)",
        dir_fis, tam, cfg.tam_memoria);
        return NULL;
    }

    log_info(logger, "[READ] Leyendo %u bytes desde dirección física %u", tam, dir_fis);

    char* lectura = malloc(tam + 1);
    memcpy(lectura, memoria_fisica + dir_fis, tam);
    lectura[tam] = '\0';

    log_info(logger, "[READ] Contenido leído: \"%s\"", lectura);

    return lectura;
}

void escribir_memoria_usuario(uint32_t direccion_fisica, char* escritura, uint32_t tamanio_escritura) {

    if (direccion_fisica + tamanio_escritura > cfg.tam_memoria) {
        log_error(logger, "Acceso fuera de memoria física (dir %u + size %u > %u)", direccion_fisica, tamanio_escritura, cfg.tam_memoria);
        return;
    }

    pthread_mutex_lock(&MEMORIA_MUTEX);

    if (!memoria_fisica) {
        log_error(logger, "memoria_fisica es NULL");
        pthread_mutex_unlock(&MEMORIA_MUTEX);
        return;
    }

    if (!escritura) {
        log_error(logger, "escritura es NULL");
        pthread_mutex_unlock(&MEMORIA_MUTEX);
        return;
    }

    // Imprimir los bytes que se van a escribir (opcional)
    for (uint32_t i = 0; i < tamanio_escritura; i++) {
        log_info(logger, "  escritura[%u] = 0x%02X (%c)", i, (unsigned char)escritura[i],
                 isprint(escritura[i]) ? escritura[i] : '.');
    }

    memcpy(memoria_fisica + direccion_fisica, escritura, tamanio_escritura);

    log_info(logger, "Escritura completada correctamente.");
    pthread_mutex_unlock(&MEMORIA_MUTEX);
}

void liberar_memoria_usuario(void) {
    if(memoria_fisica != NULL) {
        free(memoria_fisica);
        log_info(logger, "Se libero correctamente la memoria de usuario");
    }
}