#include "utils.h"

uint32_t recibir_uint32(t_buffer* payload) {
    uint32_t valor;
    memcpy(&valor, payload->stream + payload->offset, sizeof(uint32_t));
    payload->offset += sizeof(uint32_t);
    return valor;
}

char* recibir_string(t_buffer* payload) {
    uint32_t largo = recibir_uint32(payload);

    char* cadena = malloc(largo + 1);
    memcpy(cadena, payload->stream + payload->offset, largo);
    cadena[largo] = '\0';
    payload->offset += largo;

    return cadena;
}

//agrega el path donde estan las instrucciones al nombre del archivo
char* agregar_path_instrucciones(char* path) {
    char* base = strdup(cfg.path_instrucciones);
    string_append(&base,path);
    return base;
}

t_buffer* buffer_protocolo_cpu(u_int32_t entradas, u_int32_t tamanio_pag, u_int32_t niveles_tabla) {
    t_buffer* buffer = malloc(sizeof(t_buffer));
    if (!buffer) {
        return NULL;
    }
    uint32_t longitud = sizeof(u_int32_t) * 3;

    buffer->size = longitud;
    buffer->stream = malloc(longitud);
    if (!buffer->stream) {
        free(buffer);
        return NULL;
    }

    int offset = 0;

    memcpy(buffer->stream, &entradas, sizeof(u_int32_t));
    offset += sizeof(u_int32_t);

    memcpy(buffer->stream + offset, &tamanio_pag, sizeof(u_int32_t));
    offset += sizeof(u_int32_t);

    memcpy(buffer->stream + offset, &niveles_tabla, sizeof(u_int32_t));

    return buffer;

}


bool desearealizar_lectura(t_buffer* payload,
                           uint32_t* pid, 
                           uint32_t* direccion_fisica,
                           uint32_t* tamanio)
{
    if (!payload || payload->size < sizeof(uint32_t) * 3) {
        log_error(logger, "[READ‑DESER] Buffer inválido (size=%u)",
                  payload ? payload->size : 0);
        return false;
    }

    int off = 0;
    memcpy(pid, payload->stream + off, sizeof(uint32_t));
    off += sizeof(uint32_t);
    
    memcpy(direccion_fisica, payload->stream + off, sizeof(uint32_t));
    off += sizeof(uint32_t);

    memcpy(tamanio, payload->stream + off, sizeof(uint32_t));

    log_info(logger,
        "[READ‑DESER] dir_fis=%u | tam=%u | bufferSize=%u",
        *direccion_fisica, *tamanio, payload->size);

    return true;
}

t_buffer* crear_buffer_lectura(char* leido, uint32_t tamanio_leido) {
    int offset = 0;
    t_buffer* buffer_lectura = malloc(sizeof(t_buffer));
    if(!buffer_lectura) {
        return NULL;
    }

    int longitud = sizeof(uint32_t) + tamanio_leido;
    buffer_lectura->size = longitud;
    buffer_lectura->stream = malloc(longitud);
    if (!buffer_lectura->stream) {
        free(buffer_lectura);
        return NULL;
    }

    memcpy(buffer_lectura->stream, &tamanio_leido, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(buffer_lectura->stream + offset, leido, tamanio_leido);

    return buffer_lectura;
}

void desearealizar_escritura(t_buffer* payload, uint32_t* pid, uint32_t* direccion_fisica, char** escritura, uint32_t* tamanio_escritura) {
    log_info(logger, "Buffer recibido con size: %u", payload->size);
    if (!payload || !payload->stream || payload->size < sizeof(uint32_t) * 3) {
        log_error(logger, "Paquete inválido en deserializar escritura");
        return;
    }

    int offset = 0;
    memcpy(pid, payload->stream + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(direccion_fisica, payload->stream + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(tamanio_escritura, payload->stream + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    if (payload->size != offset + *tamanio_escritura) {
        log_error(logger, "Tamaño del buffer no coincide con lo esperado (esperado: %u, real: %u)", offset + *tamanio_escritura, payload->size);
        return;
    }

    *escritura = malloc(*tamanio_escritura + 1);
    if (*escritura == NULL) {
        log_error(logger, "No se pudo alocar memoria para escritura");
        return;
    }

    memcpy(*escritura, payload->stream + offset, *tamanio_escritura);
    (*escritura)[*tamanio_escritura] = '\0';
}


/* Esto es para probar las funciones de leer y escribir, lo dejo aca asi probamos rapido, hay
que pegarlo en memoria.c despues de iniciar la ram
    char* a_escribir = "hola_soy_fran";
    uint32_t tamanio = string_length(a_escribir);
    escribir_memoria_usuario(100, a_escribir, tamanio);

    char* leido = leer_memoria_usuario(100, tamanio);
    log_info(logger, "lei el string: %s", leido);
*/
