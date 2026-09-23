#include "planificador.h"

int main(int argc, char* argv[]) {
    // 1. Validar parámetros iniciales requeridos: [Archivo Config] [Path Job Inicial][cite: 1]
    if (argc < 3) {
        printf("Uso: ./bin/planificador [Archivo Config] [Path Job Inicial]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];
    char* path_job_inicial = argv[2]; 

    // 2. Inicializar Logger y Config
    iniciar_logger_config(path_config);
    log_info(logger, "Iniciando Planificador. Job Inicial: %s", path_job_inicial);

    // 3. Conectar como Cliente a Placa y Storage[cite: 1]
    socket_placa = conectar_con_placa();
    socket_storage = conectar_con_storage();

    if(socket_placa == -1 || socket_storage == -1) {
        log_warning(logger, "Fallo alguna conexión inicial. Verificá que Placa y Storage estén corriendo.");
    }

    // 4. Levantar servidor multihilo para escuchar a los Cores[cite: 1]
    char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    int socket_servidor = iniciar_servidor(puerto_escucha);
    log_info(logger, "Planificador escuchando conexiones de Cores en puerto %s", puerto_escucha);

    while (1) {
        int socket_core = esperar_cliente(socket_servidor);
        if (socket_core != -1) {
            pthread_t hilo_core;
            int* fd_pasar = malloc(sizeof(int));
            *fd_pasar = socket_core;
            
            // 5. Atender de forma concurrente las peticiones de los Cores[cite: 1]
            pthread_create(&hilo_core, NULL, atender_core, fd_pasar);
            pthread_detach(hilo_core);
        }
    }
    //inicializacion de listas 
    colaNew = list_create();

    //Crear primer Job y encolarlo
    t_job* primerJob= malloc(sizeof(t_job));

    primerJob->path=malloc(strlen(path_job_inicial)+1);
    strcpy(primerJob->path,path_job_inicial);

    primerJob->JID=contadorJID;
    contadorJID++;

    primerJob->estado = NEW;

    list_add(colaNew,primerJob);
    
    finalizar_planificador();
    return EXIT_SUCCESS;
}


//Corto plazo FIFO-->LAU
//Corto plazo HRRN-->David
//Corto plazo RR --> David

void corto_plazo() {
    char* algoritmo_config = config_get_string_value(config, "ALGORITMO_PLANIFICACION");
    if (string_equals_ignore_case(algoritmo_config, "FIFO")) {
        planificar_fifo_corto_plazo();
    }
    else if (string_equals_ignore_case(algoritmo_config, "HRRN")) {
        planificar_sjf_corto_plazo();
    }
    else if (string_equals_ignore_case(algoritmo_config, "RR")) {
        planificar_srt_corto_plazo();
    }
    else {
        log_error(logger, "Algoritmo desconocido para planificador de corto plazo.");
    }
    return;
}

void planificar_rr_corto_plazo(){
    int32_t quantum = atoi(config_get_string_value(config, "RR_QUANTUM"));
    bool esta_vacia = list_is_empty(cola_ready);
    if(esta_vacia){
        //espera semaforo de largo plazo a que haya al menos un job
    }
    t_job* job = list_get(cola_ready, 0);
    //antes de mmandarlo a ejecutar le creas el temporal create, que deberia esta en el struct del job
    pasar_a_exec(job);

}

void pasar_a_exec(){
    //aca
}

void planificar_hrrn_corto_plazo(){

}
