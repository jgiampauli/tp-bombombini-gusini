#ifndef DUMP_H
#define DUMP_H

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdint.h>
#include <stdbool.h>
#include "paginacion.h"
#include "memoria_config.h"
#include "memoria_ctrl.h"
#include "memoria_wri.h"
#include <commons/temporal.h>
#include <commons/memory.h>

void dump_tabla(FILE*, t_tabla_pagina*, int);
int dump_memoria_proceso_a_archivo(t_tabla_pagina*, uint32_t);


#endif