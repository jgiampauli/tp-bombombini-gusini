#include "swap.h"

static pthread_mutex_t mutex_swap;
static t_dictionary* procesos_suspendidos;
static t_swap_manager* swap;
static pthread_mutex_t mutex_bitmap_swap;
static pthread_mutex_t mutex_procesos_suspendidos;
static FILE* archivo;

int iniciar_swap(char* ubicacion, uint32_t tamanio) {
   swap = malloc(sizeof(t_swap_manager));
   archivo = fopen(ubicacion, "a+");

   if(!archivo) {
    log_error(logger, "Error al crear archivo para SWAP");
    return -1;
   } 
   // inicio mmap: fd, tamanio, y defino el mmap
   swap->fd_swap = fileno(archivo);
   swap->tamanio_archivo = tamanio;
   ftruncate(swap->fd_swap,tamanio);
   swap->map_swap = mmap(NULL, swap->tamanio_archivo,  PROT_READ | PROT_WRITE, MAP_SHARED, swap->fd_swap, 0);
   if(swap->map_swap == MAP_FAILED) {
    log_error(logger, "Error al iniciar mmap");
    return -1;
   } 
   // bitmap, cada frame de swap tiene el mismo tamano que el frame de memoria ram
   int bits_bitmap = (swap->tamanio_archivo / cfg.tam_pagina);
   int total_bytes = ceil((double) bits_bitmap / 8.0);
   char* bitarray = calloc(total_bytes, sizeof(char));
   swap->bitmap_swap = bitarray_create_with_mode(bitarray,total_bytes, LSB_FIRST);
   //inicio semaforo y diccionario para guardar las entradas que tiene en swap 
   pthread_mutex_init(&mutex_swap, 0);
   procesos_suspendidos = dictionary_create();
   return 0;
}

int agregar_entrada_a_swap(uint32_t pid, uint32_t tam_pag, t_pagina* pag) {
    t_entrada_swap* nueva_entrada = malloc(sizeof(t_entrada_swap));
    nueva_entrada->esta_en_swap = true;
    nueva_entrada->pid = pid;
    nueva_entrada->pagina_a_suspender = pag;
    log_info(logger,"Se creo una nueva entrada para ingresar en swap para PID: %d", nueva_entrada->pid);

   int pos_libre = posicion_disponible_swap();
   if(pos_libre < 0) {
      log_error(logger, "NO hay suficiente espacio o no se pudo ubicar la entrada del proceso PID: %d", pid);
      free(nueva_entrada);
      return -1;
   }
    char* instruccion_completa = leer_memoria_usuario(pag->marco *tam_pag, tam_pag);
   nueva_entrada->posicion_swap = pos_libre;
   void* destino = swap->map_swap + pos_libre * tam_pag;
   pthread_mutex_lock(&mutex_swap);
    memcpy(destino, instruccion_completa, tam_pag);
    msync(destino, tam_pag, MS_SYNC);
   //memcpy(destino,(void*) instruccion_completa, sizeof(tam_pag));
   pthread_mutex_unlock(&mutex_swap);

   ocupar_frame_swap(pos_libre);
   marcar_frame_libre(pag->marco);

    pthread_mutex_lock(&mutex_procesos_suspendidos);
    char* buscador = string_itoa(pid);
    t_list* res = (t_list *)dictionary_get(procesos_suspendidos,buscador);
    if(!res) {
        t_list* nuevo_pid = list_create();
        list_add(nuevo_pid, (void*)nueva_entrada);
        dictionary_put(procesos_suspendidos, buscador, nuevo_pid);
        free(buscador);
        pthread_mutex_unlock(&mutex_procesos_suspendidos);
        return 1;
    }
    list_add(res, (void*)nueva_entrada);
    free(buscador);
    pthread_mutex_unlock(&mutex_procesos_suspendidos);

   return 1;
}

int posicion_disponible_swap(){
    pthread_mutex_lock(&mutex_bitmap_swap);
    for (int i = 0; i < bitarray_get_max_bit(swap->bitmap_swap); i++)
    {
        if (bitarray_test_bit(swap->bitmap_swap, i) == 0)
        {
            bitarray_set_bit(swap->bitmap_swap, i);
            pthread_mutex_unlock(&mutex_bitmap_swap);
            return i;
        }
    }
    pthread_mutex_unlock(&mutex_bitmap_swap);
    return -1;
}

void ocupar_frame_swap(uint32_t numero_frame) {
    pthread_mutex_lock(&mutex_bitmap_swap);
    bitarray_set_bit(swap->bitmap_swap, numero_frame);
    pthread_mutex_unlock(&mutex_bitmap_swap);
}

uint32_t cantidad_entradas_en_suspendido(uint32_t pid) {
    char* buscador = string_itoa(pid);
    t_list* lista_entradas = (t_list*)dictionary_get(procesos_suspendidos, buscador);
    if(!lista_entradas) {
        log_error(logger, "NO se encontraron las entradas asociada a ese pid");
        free(buscador);
        return 0;
    }
    free(buscador);
    return list_size(lista_entradas);
}

int desuspendiendo_contenido(uint32_t frames_necesarios ,uint32_t pid, void** entradas, t_tabla_pagina* tabla){
    int frame_disponible;
    char* buscador = string_itoa(pid);
    pthread_mutex_lock(&mutex_swap);
    pthread_mutex_lock(&mutex_bitmap_swap);
    t_list* contenido_suspendido = (t_list*)dictionary_get(procesos_suspendidos, buscador);
    if (!contenido_suspendido) {
        log_error(logger, "No hay contenido suspendido para PID %d", pid);
        pthread_mutex_unlock(&mutex_swap);
        pthread_mutex_unlock(&mutex_bitmap_swap);
        free(buscador);
        return -1;
    }
    int tam_lista = list_size(contenido_suspendido);
    for(int i = 0; i < frames_necesarios && i < tam_lista; i++) {
        t_entrada_swap* entrada = (t_entrada_swap*)list_get(contenido_suspendido, i);

        frame_disponible = asignar_marco_libre();
        entrada->esta_en_swap = false;
        if(frame_disponible < 0) {
            log_error(logger, "Error no hay frames disponibles, saliendo de desuspender proceso [%d]", pid);
            free(buscador);
            pthread_mutex_unlock(&mutex_swap);
            pthread_mutex_unlock(&mutex_bitmap_swap);
            return -1;
        }

        void* a_copiar = malloc(cfg.tam_pagina);
        void* pos = swap->map_swap + (entrada->posicion_swap * cfg.tam_pagina);
        entrada->pagina_a_suspender->marco = frame_disponible;
        
        memcpy(a_copiar, pos, cfg.tam_pagina);

        escribir_memoria_usuario(frame_disponible * cfg.tam_pagina, (char*) a_copiar, cfg.tam_pagina);
        free(a_copiar);
        bitarray_clean_bit(swap->bitmap_swap, entrada->posicion_swap);
    }
    
    pthread_mutex_unlock(&mutex_swap);
    pthread_mutex_unlock(&mutex_bitmap_swap);
    free(buscador);
    log_info(logger, "Todo el contenido suspendido se volvio a escribir en memoria de PID [%d]", pid);
    return 1;
}

void liberar_swap(void) {
    if (swap != NULL) {
        if (swap->map_swap != NULL && swap->map_swap != MAP_FAILED) {
            munmap(swap->map_swap, swap->tamanio_archivo);
            swap->map_swap = NULL;
            log_info(logger, "Libero map swap");
        }

        if (swap->bitmap_swap != NULL) {
            free(swap->bitmap_swap->bitarray);
            bitarray_destroy(swap->bitmap_swap);
            swap->bitmap_swap = NULL;
            log_info(logger, "Destruyo bitarray swap");
        }

        if (swap->fd_swap != -1) {
            close(swap->fd_swap);
            swap->fd_swap = -1;
            fclose(archivo);
            log_info(logger, "Cierro archivo swap");
        }

        free(swap);
        swap = NULL;
    }

    if (procesos_suspendidos != NULL) {
        dictionary_destroy_and_destroy_elements(procesos_suspendidos, free); // O el destructor que uses
        procesos_suspendidos = NULL;
        log_info(logger, "Destruyo diccionario procesos supendidos swap");
    }

    pthread_mutex_destroy(&mutex_swap);
    log_info(logger, "Destruyo mutex swap");
}