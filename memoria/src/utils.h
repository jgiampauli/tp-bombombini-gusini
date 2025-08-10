#include "../../utils/include/utilsHandshake.h"
#include "../../utils/include/utils.h"
#include "commons/string.h"
#include "memoria_config.h"
#include "errno.h"

char* recibir_string( t_buffer* );
uint32_t recibir_uint32(t_buffer*);
char* agregar_path_instrucciones(char*);
t_paquete* crear_paquete_instruccion(char* instruccion, uint8_t codigo_operacion);
t_buffer* buffer_protocolo_cpu(u_int32_t entradas, u_int32_t tamanio_pag, u_int32_t niveles_tabla);
bool desearealizar_lectura(t_buffer* , uint32_t*,uint32_t*, uint32_t*);
t_buffer* crear_buffer_lectura(char*, uint32_t);
void desearealizar_escritura(t_buffer*, uint32_t*, uint32_t*, char**, uint32_t*);

// void enviar_paquete(t_paquete*, int socket, uint8_t);