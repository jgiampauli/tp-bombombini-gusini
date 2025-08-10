#include "procesos.h"

static t_list* lista_procesos;
static pthread_mutex_t mutex_lista_procesos;

void iniciar_lista_procesos(void){
    lista_procesos = list_create();
    pthread_mutex_init(&mutex_lista_procesos, NULL);
}

void agregar_proceso(t_proceso_mem* proceso) {
    pthread_mutex_lock(&mutex_lista_procesos);
    list_add(lista_procesos, proceso);
    pthread_mutex_unlock(&mutex_lista_procesos);
}

int iniciar_proceso_en_memoria(t_buffer* payload){
    
    t_proceso_mem* proceso = proceso_mem_create();
    if(!proceso) {
        log_error(logger, "No hay espacio para crear el proceso");
        return 0;
    }
    char* path = recibir_string(payload);
    if(!path) {
        log_error(logger,"Error al crear path");
        return 0;
    }
    
    proceso->archivo = agregar_path_instrucciones(path);
    proceso->pid = recibir_uint32(payload);
    log_info(logger, "PID: %d \n", proceso->pid);
    log_info(logger, "archivo %s", proceso->archivo);
    proceso->tam_proceso = recibir_uint32(payload);
    iniciar_metricas(proceso);
    cargar_instrucciones_proceso(proceso); 
    uint32_t paginas_necesarias = (proceso->tam_proceso + cfg.tam_pagina - 1) / cfg.tam_pagina;
    proceso->tabla_paginas = crear_tabla(1, &paginas_necesarias);
    //faltaria una validacion para saber si hay espacio en memoria
    // if(espacio_disponible() <= 0) {
    //     log_error(logger, "No hay espacio disponible en memoria");
    //     return 0;
    // }    
    agregar_proceso(proceso);

    log_info(logger, "## PID: %d - Proceso Creado - Tamanio: %d", proceso->pid, proceso->tam_proceso);
    // char* clave_pid = string_itoa(proceso->pid);
    // char* clave_pid_dup = strdup(clave_pid); // LIBERAR DESPUES CUANDO SE DESTRUYA EL DICCIONARIO
    // dictionary_put(pid_instrucciones, clave_pid_dup, (void*) proceso->instrucciones);
    // free(clave_pid);
    free(path);
    return 1;
}

t_proceso_mem* proceso_mem_create(void) {
    t_proceso_mem* proceso = malloc(sizeof(t_proceso_mem));
    proceso->instrucciones = list_create();
    proceso->metricas = dictionary_create();
    proceso->archivo = NULL;
    return proceso;
}

void iniciar_metricas(t_proceso_mem* proceso) {
    char* metricas[] = {"ACCESOS_TP", "INSTRUCCIONES_SOLICITADAS", "BAJADAS_SWAP", "SUBIDAS_MP", "LECTURAS", "ESCRITURAS"};
    for (int i = 0; i < 6; i++) {
        int* contador = malloc(sizeof(int));
        *contador = 0;
        dictionary_put(proceso->metricas, metricas[i], contador);
    }
}

void aumentar_metrica(t_dictionary* dictionary, char* key) {
    if(!dictionary_has_key(dictionary, key)) {
        log_info(logger, "Metrica no encontrada");
        return;
    } 
    int* valor =  (int*)dictionary_get(dictionary, key);
    (*valor)++;
    
    dictionary_put(dictionary, key, (void *) valor);
}

void cargar_instrucciones_proceso(t_proceso_mem* proceso) {
    FILE* archivo = fopen(proceso->archivo, "r");
    if (!archivo) {
        log_error(logger, "No se pudo abrir el archivo %s", proceso->archivo);
        return;
    }

    char* linea = NULL;
    size_t len = 0;

    while (getline(&linea, &len, archivo) != -1) {
        linea[strcspn(linea, "\n")] = '\0'; 
        list_add(proceso->instrucciones, strdup(linea));
    }

    free(linea);
    fclose(archivo);

    log_info(logger, "Instrucciones cargadas para PID %d (%d instrucciones)", 
             proceso->pid, list_size(proceso->instrucciones));
}

/*t_proceso_mem* buscar_proceso_por_pid_mem(uint32_t pid) {
    
    bool _coincide_pid(void* elem) 
    {
        t_proceso_mem* aux_proceso = (t_proceso_mem*)elem;
        return aux_proceso->pid == pid;
    }
    pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso_mem* res = list_find(lista_procesos, _coincide_pid );
    pthread_mutex_lock(&mutex_lista_procesos);
    return res;
}*/

t_proceso_mem* buscar_proceso_por_pid_mem(uint32_t pid) {
    t_proceso_mem* resultado = NULL;
    pthread_mutex_lock(&mutex_lista_procesos);

    int total = list_size(lista_procesos);
    for (int i = 0; i < total; i++) {
        t_proceso_mem* p = list_get(lista_procesos, i);
        if (p->pid == pid) {
            resultado = p;
            break;
        }
    }
    

    pthread_mutex_unlock(&mutex_lista_procesos);
    return resultado;
}

void remover_proceso_de_lista_procesos(uint32_t pid) {
    pthread_mutex_lock(&mutex_lista_procesos);

    int total = list_size(lista_procesos);
    for (int i = 0; i < total; i++) {
        t_proceso_mem* p = list_get(lista_procesos, i);
        if (p->pid == pid) {
            list_remove(lista_procesos, i);
            break;
        }
    }

    pthread_mutex_unlock(&mutex_lista_procesos);
}


void proceso_destroyer(void* proceso) {

    if (!proceso) {
        log_warning(logger, "Intento de destruir proceso NULL");
        return;
    }
    t_proceso_mem* p = (t_proceso_mem *)proceso;

    log_info(logger, "Destruyendo proceso PID %d %p", p->pid, p);

    if (p->metricas) log_info(logger, "  - metricas %p", p->metricas);
    if (p->instrucciones) log_info(logger, "  - instrucciones %p", p->instrucciones);
    if (p->tabla_paginas) log_info(logger, "  - tabla_paginas %p", p->tabla_paginas);
    if (p->archivo) log_info(logger, "  - archivo %p", p->archivo);

    mostrar_metricas(p->pid, p->metricas);
    destruir_lista_instrucciones(p->instrucciones);
    eliminar_metricas(p->metricas);
    eliminar_tabla(p->tabla_paginas);
    free(p->archivo);
    remover_proceso_de_lista_procesos(p->pid);
    free(p);
}


void eliminar_lista_procesos(void) {
    list_destroy_and_destroy_elements(lista_procesos,proceso_destroyer);
    pthread_mutex_destroy(&mutex_lista_procesos);
    log_info(logger, "Lista de procesos eliminada correctamente");
    return;
}

void mostrar_metricas(uint32_t pid, t_dictionary* metricas) {
    int* accesos_tp   = dictionary_get(metricas, "ACCESOS_TP");
    int* instr_sol    = dictionary_get(metricas, "INSTRUCCIONES_SOLICITADAS");
    int* bajadas_swap = dictionary_get(metricas, "BAJADAS_SWAP");
    int* subidas_mp   = dictionary_get(metricas, "SUBIDAS_MP");
    int* lecturas     = dictionary_get(metricas, "LECTURAS");
    int* escrituras   = dictionary_get(metricas, "ESCRITURAS");

    log_info(logger, "Destrucción de Proceso: ## PID: %d - Proceso Destruido - Metricas -Acc.T.Pag %d; Inst.Sol.: %d; SWAP: %d; Mem.Prin.: %d; Lec.Mem.: %d; Esc.Mem.: %d",
        pid,
        accesos_tp ? *accesos_tp : 0,
        instr_sol ? *instr_sol : 0,
        bajadas_swap ? *bajadas_swap : 0,
        subidas_mp   ? *subidas_mp   : 0,
        lecturas     ? *lecturas     : 0,
        escrituras   ? *escrituras   : 0);
}

// void logear_metricas(char* key, void* value){
//     log_info(logger, "[%s] : %d", key, *(int*) value);
// }

void eliminar_metricas(t_dictionary* diccionario){
    dictionary_destroy_and_destroy_elements(diccionario, free);
}

void destruir_lista_instrucciones(void* elemento) {
    list_destroy_and_destroy_elements((t_list*)elemento, free);
}

t_tabla_pagina* tabla_principal_de_pid(int pid) {
    t_tabla_pagina* raiz = NULL;

    pthread_mutex_lock(&mutex_lista_procesos);

    int total = list_size(lista_procesos);
    for (int i = 0; i < total; i++) {
        t_proceso_mem* proc = list_get(lista_procesos, i);
        if (proc->pid == pid) {
            raiz = proc->tabla_paginas;
            break;
        }
    }

    pthread_mutex_unlock(&mutex_lista_procesos);
    return raiz;
}

int suspender_proceso(t_proceso_mem* proceso){
    if(proceso->tabla_paginas == NULL) {
        log_error(logger, "Error al suspender proceso, el proceso con PID: %d no tiene tabla de paginas", proceso->pid);
        return -1;
    }
    t_tabla_pagina* tabla = proceso->tabla_paginas;
    int init = 0;
    int* res = &init;
    recorrer_tabla_a_suspender(proceso->pid, tabla, 0, res);
    if(res > 0) {
        log_info(logger, "Proceso [%d] suspendido, con [%d] entradas suspendidas ", proceso->pid, *res);
        return 1;
    } else {
        log_error(logger, "Fallo al suspender proceso con PID [%d]", proceso->pid);
        return -1;
    }
}

void recorrer_tabla_a_suspender(uint32_t pid,t_tabla_pagina* tabla, uint32_t nivel, int* pags_suspendidas) {
    if(tabla == NULL) return;

    for(int i = 0; i < cfg.entradas_por_tabla; i++) {
        void* entrada = tabla->entradas[i];
        if(entrada == NULL) continue;

        if(tabla->entradas[i] == NULL) {
            continue;
        }
        if(tabla->es_ultimo_nivel){
            t_pagina* pagina = (t_pagina*)entrada;
            if(pagina->esta_presente && pagina->marco >= 0 && pagina->marco < (cfg.tam_memoria / cfg.tam_pagina)){
                agregar_entrada_a_swap(pid, cfg.tam_pagina,pagina);
                log_info(logger, "Se agrego la entrada [%d] a SWAP de PID %d", i, pid);
                (*pags_suspendidas)++;
            }
        } else {
            log_trace(logger, "No hay pagina para suspender en este nivel: %d", nivel);
            t_tabla_pagina* siguiente_nivel = (t_tabla_pagina*)tabla->entradas[i];
            recorrer_tabla_a_suspender(pid, siguiente_nivel, nivel + 1, pags_suspendidas);
        }
    }
}

int desuspender_proceso(t_proceso_mem* proceso) {
    uint32_t frames_necesarios = cantidad_entradas_en_suspendido(proceso->pid);
    if(frames_necesarios > frames_disponibles()) {
        log_error(logger, "NO hay suficientes frames disponibles para desuspender el proceso [%d]", proceso->pid);
        return -1;
    }
    if (desuspendiendo_contenido(frames_necesarios, proceso->pid, proceso->tabla_paginas->entradas, proceso->tabla_paginas) > 0){
        log_info(logger, "Se pudo traer devuelta lo suspendido en PID [%d]", proceso->pid);
        return 1;
    } else {
        log_error(logger, "Algo ocurrio a la hora de desuspender PID [%d]", proceso->pid);
        return -1;
    }
}