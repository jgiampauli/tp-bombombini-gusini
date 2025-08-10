#include "dump.h"

void dump_tabla(FILE* archivo, t_tabla_pagina* tabla, int nivel_actual) {
    if (tabla == NULL) return;

    for (int i = 0; i < cfg.entradas_por_tabla; i++) {
        void* entrada = tabla->entradas[i];
        if (entrada == NULL) continue;
        
        if (tabla->es_ultimo_nivel) {
            t_pagina* pagina = (t_pagina*)entrada;

            if (pagina->esta_presente) {
                uint32_t direccion_fisica = pagina->marco * cfg.tam_pagina;
                void* contenido = leer_memoria_usuario(direccion_fisica, cfg.tam_pagina);
                
                char* dump_str = mem_hexstring(contenido, cfg.tam_pagina);
                fprintf(archivo, "%s\n", dump_str);
                free(dump_str);
                free(contenido);
            }
        } else {
            dump_tabla(archivo, (t_tabla_pagina*)entrada, nivel_actual + 1);
        }
    }
}


int dump_memoria_proceso_a_archivo(t_tabla_pagina* tabla_raiz, uint32_t pid) {
    char* timestamp = temporal_get_string_time("%y%m%dT%H%M%S");

    char path_completo[256];
    snprintf(path_completo, sizeof(path_completo), "%s/%u-%s.dmp", cfg.dump_path, pid, timestamp);

    FILE* archivo = fopen(path_completo, "wb");
    if (!archivo) {
        log_error(logger, "Error al crear el archivo de dump");
        free(timestamp);
        return 0;
    }

    dump_tabla(archivo, tabla_raiz, 0);

    fclose(archivo);
    log_info(logger, "Dump guardado en: %s\n", path_completo);
    free(timestamp);
    return 1;
}