#include "cpuKernel.h"
#include <errno.h>

volatile sig_atomic_t hay_interrupt = 0;
pthread_mutex_t mutex_interrupt;

t_paquete* crear_paquete_handshake_kernel_cpu(uint8_t codigo_operacion, uint32_t pid, uint32_t pc) {
    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size = sizeof(uint32_t) + sizeof(uint32_t);
    buffer->offset = 0;
    buffer->stream = malloc(buffer->size);

    memcpy(buffer->stream + buffer->offset, &pid, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    memcpy(buffer->stream + buffer->offset, &pc, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = codigo_operacion;
    paquete->buffer = buffer;

    return paquete;
}

t_paquete* crear_paquete_syscall_exit(uint8_t codigo_operacion, char* nombre, uint32_t pid, uint32_t pc) {
    t_package_syscall_exit exit;

    exit.nombre = string_duplicate(nombre);
    exit.nombreLargo = strlen(nombre) + 1;
    exit.pid = pid;
    exit.pc = pc;

    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size = sizeof(uint32_t) + exit.nombreLargo + sizeof(uint32_t) + sizeof(uint32_t);
    buffer->offset = 0;
    buffer->stream = malloc(buffer->size);

    memcpy(buffer->stream + buffer->offset, &exit.nombreLargo, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    memcpy(buffer->stream + buffer->offset, exit.nombre, exit.nombreLargo);
    buffer->offset += exit.nombreLargo;

    memcpy(buffer->stream + buffer->offset, &exit.pid, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    memcpy(buffer->stream + buffer->offset, &exit.pc, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);


    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = codigo_operacion;
    paquete->buffer = buffer;

    free(exit.nombre);

    return paquete;
}

t_paquete* crear_paquete_syscall_init_proc(uint8_t codigo_operacion, char* pseudocodigo, uint32_t tamanio , char* nombre, uint32_t pid, uint32_t pc) {
    t_package_syscall_init_proc init;

    init.nombre = string_duplicate(nombre);
    init.nombreLargo = strlen(nombre) + 1;
    init.pseudocodigo = string_duplicate(pseudocodigo);
    init.nombreLargoPseudocodigo = strlen(pseudocodigo) + 1;
    init.pid = pid;
    init.pc = pc;
    init.tamanio = tamanio;  // 👈 ¡esto faltaba!

    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size =
        sizeof(uint32_t) + init.nombreLargoPseudocodigo +  // pseudocodigo
        sizeof(uint32_t) + init.nombreLargo +              // nombre
        sizeof(uint32_t) +                                 // PID
        sizeof(uint32_t) +                                 // PC
        sizeof(uint32_t);                                  // tamanio

    buffer->offset = 0;
    buffer->stream = malloc(buffer->size);

    // 1. Largo pseudocodigo
    memcpy(buffer->stream + buffer->offset, &init.nombreLargoPseudocodigo, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    // 2. pseudocodigo
    memcpy(buffer->stream + buffer->offset, init.pseudocodigo, init.nombreLargoPseudocodigo);
    buffer->offset += init.nombreLargoPseudocodigo;

    // 3. Largo nombre
    memcpy(buffer->stream + buffer->offset, &init.nombreLargo, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    // 4. nombre
    memcpy(buffer->stream + buffer->offset, init.nombre, init.nombreLargo);
    buffer->offset += init.nombreLargo;

    // 5. pid
    memcpy(buffer->stream + buffer->offset, &init.pid, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    // 6. pc
    memcpy(buffer->stream + buffer->offset, &init.pc, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    // 7. tamanio
    memcpy(buffer->stream + buffer->offset, &init.tamanio, sizeof(uint32_t));
    buffer->offset += sizeof(uint32_t);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = codigo_operacion;
    paquete->buffer = buffer;

    // Libero strings duplicados
    free(init.nombre);
    free(init.pseudocodigo);

    return paquete;
}



void* serializar_paquete_kernel_cpu(t_paquete* paquete, uint32_t* total_size_out){
    uint32_t total_size = sizeof(uint8_t) + sizeof(uint32_t) + paquete->buffer->size;
    void* a_enviar = malloc(total_size);
    int offset = 0;

    memcpy(a_enviar + offset, &paquete->codigo_operacion, sizeof(uint8_t));
    offset += sizeof(uint8_t);
    memcpy(a_enviar + offset, &paquete->buffer->size, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    memcpy(a_enviar + offset, paquete->buffer->stream, paquete->buffer->size);

    if (total_size_out) *total_size_out = total_size;
    // for (int i = 0; i < total_size; i++) {
    //     printf("%02X ", ((unsigned char*)a_enviar)[i]);
    // }
    // printf("\n");

    return a_enviar;
}

void destruir_paquete_kernel_cpu(t_paquete* paquete) {
    if (paquete) {
        if (paquete->buffer) {
            free(paquete->buffer->stream);
            free(paquete->buffer);
        }
    free(paquete);
    }
}

t_package_kernel_cpu* deserializar_kernel_cpu(t_buffer* buffer) {
    t_package_kernel_cpu* kernelCpu = malloc(sizeof(t_package_kernel_cpu));
    int offset = 0;

    memcpy(&kernelCpu->pid, buffer->stream + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(&kernelCpu->pc, buffer->stream + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    return kernelCpu;
}

t_package_syscall_exit* deserializar_sycall_exit(t_buffer* buffer) {
    if (!buffer || !buffer->stream) return NULL;

    void* stream = buffer->stream;
    t_package_syscall_exit* exit = malloc(sizeof(t_package_syscall_exit));
    if (!exit) return NULL;

    memset(exit, 0, sizeof(t_package_syscall_exit));

    if (buffer->size < sizeof(uint32_t) * 3 + 1) {
        free(exit);
        return NULL;
    }

    memcpy(&(exit->nombreLargo), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);

    if (exit->nombreLargo == 0 || exit->nombreLargo > buffer->size) {
        free(exit);
        return NULL;
    }

    exit->nombre = malloc(exit->nombreLargo + 1);
    if (!exit->nombre) {
        free(exit);
        return NULL;
    }

    memcpy(exit->nombre, stream, exit->nombreLargo);
    exit->nombre[exit->nombreLargo] = '\0';
    stream += exit->nombreLargo;

    memcpy(&(exit->pid), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);

    memcpy(&(exit->pc), stream, sizeof(uint32_t));


    return exit;
}


t_package_syscall_init_proc* deserializar_sycall_init_proc(t_buffer* buffer) {
    if (!buffer || !buffer->stream) return NULL;

    void* stream = buffer->stream;
    t_package_syscall_init_proc* init = malloc(sizeof(t_package_syscall_init_proc));
    if (!init) return NULL;

    memset(init, 0, sizeof(t_package_syscall_init_proc));

    // 1. Leer nombreLargo
    memcpy(&(init->nombreLargo), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);

    // 2. Leer pseudocodigo (string de longitud nombreLargoPseudocodigo)
    init->pseudocodigo = malloc(init->nombreLargo);
    memcpy(init->pseudocodigo, stream, init->nombreLargo);
    stream += init->nombreLargo;

    // 3. Leer nombreLargoPseudocodigo
    memcpy(&(init->nombreLargoPseudocodigo), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);

    // 4. Leer nombre (string de longitud nombreLargoPseudocodigo)
    init->nombre = malloc(init->nombreLargoPseudocodigo);
    memcpy(init->nombre, stream, init->nombreLargoPseudocodigo);
    stream += init->nombreLargoPseudocodigo;

    // 5. Leer PID
    memcpy(&(init->pid), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);

    // 6. Leer PC
    memcpy(&(init->pc), stream, sizeof(uint32_t));
    stream += sizeof(uint32_t);

    // 7. Leer tamanio
    memcpy(&(init->tamanio), stream, sizeof(uint32_t));

    return init;
}


void* serializar_paquete_syscall_exit(t_paquete* paquete, uint32_t* bytes_out) {
    uint32_t total_size = sizeof(uint8_t) + sizeof(uint32_t) + sizeof(uint32_t) + paquete->buffer->size;
    void* buffer = malloc(total_size);
    int offset = 0;

    memcpy(buffer + offset, &paquete->codigo_operacion, sizeof(uint8_t));
    offset += sizeof(uint8_t);

    memcpy(buffer + offset, &paquete->buffer->size, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(buffer + offset, &paquete->buffer->size, sizeof(uint32_t));
    offset += sizeof(uint32_t);

    memcpy(buffer + offset, paquete->buffer->stream, paquete->buffer->size);

    if (bytes_out) *bytes_out = total_size;
    return buffer;
}