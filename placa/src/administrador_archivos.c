#include "administrador_archivos.h"
#include <string.h>


static void destruir_instrucciones(void* elemento) {
    list_destroy_and_destroy_elements(elemento, free);
}

bool crear_memoria_instrucciones_job(int jid, char* nombre_archivo) {
    char* path_base = config_get_string_value(config, "PATH_INSTRUCCIONES");
    if (path_base == NULL || path_base[0] == '\0' ||
        nombre_archivo == NULL || nombre_archivo[0] == '\0') {
        log_error(logger, "Ruta de instrucciones inválida para el JID %d", jid);
        return false;
    }

    size_t largo_base = strlen(path_base);
    bool tiene_separador = largo_base > 0 &&
        (path_base[largo_base - 1] == '/' || path_base[largo_base - 1] == '\\');
    char* path_completo = string_from_format("%s%s%s", path_base,
                                             tiene_separador ? "" : "/",
                                             nombre_archivo);
    if (path_completo == NULL) {
        log_error(logger, "No se pudo construir la ruta de instrucciones para el JID %d", jid);
        return false;
    }
    
    FILE* archivo = fopen(path_completo, "r");
    if (archivo == NULL) {
        log_error(logger, "No se pudo abrir el archivo %s", path_completo);
        free(path_completo);
        return false;
    }

    t_list* lista_instrucciones = list_create();
    char* linea = NULL;
    size_t len = 0;

    while (getline(&linea, &len, archivo) != -1) {
        char* instruccion = string_duplicate(linea);
        string_trim(&instruccion);
        if (!string_is_empty(instruccion)) {
            list_add(lista_instrucciones, instruccion);
        } else {
            free(instruccion);
        }
    }
    if (ferror(archivo)) {
        log_error(logger, "Error al leer el archivo de instrucciones %s", path_completo);
        free(linea);
        fclose(archivo);
        free(path_completo);
        list_destroy_and_destroy_elements(lista_instrucciones, free);
        return false;
    }
    free(linea);
    fclose(archivo);
    free(path_completo);

    char* jid_str = string_itoa(jid);
    pthread_mutex_lock(&mutex_memoria_placa);
    if (dictionary_has_key(memoria_instrucciones, jid_str)) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        free(jid_str);
        list_destroy_and_destroy_elements(lista_instrucciones, free);
        log_error(logger, "Ya existen instrucciones para el JID %d", jid);
        return false;
    }
    dictionary_put(memoria_instrucciones, jid_str, lista_instrucciones);
    pthread_mutex_unlock(&mutex_memoria_placa);
    free(jid_str);

    log_info(logger, "## JID: %d - Job Creado", jid); 
    return true;
}

char* obtener_instruccion(int jid, int pc) {
    char* jid_str = string_itoa(jid);
    pthread_mutex_lock(&mutex_memoria_placa);
    t_list* instrucciones = dictionary_get(memoria_instrucciones, jid_str);

    if (instrucciones != NULL && pc >= 0 && pc < list_size(instrucciones)) {
        char* instruccion = string_duplicate(list_get(instrucciones, pc));
        pthread_mutex_unlock(&mutex_memoria_placa);
        free(jid_str);
        log_info(logger, "## JID: %d - Obtener instrucción: %d - Instrucción: %s", jid, pc, instruccion);
        return instruccion;
    }
    
    pthread_mutex_unlock(&mutex_memoria_placa);
    free(jid_str);
    log_warning(logger, "JID %d no tiene instrucción en PC %d", jid, pc);
    return string_duplicate("EXIT");
}

void eliminar_memoria_instrucciones_job(int32_t jid) {
    char* jid_str = string_itoa(jid);
    pthread_mutex_lock(&mutex_memoria_placa);
    dictionary_remove_and_destroy(memoria_instrucciones, jid_str, destruir_instrucciones);
    pthread_mutex_unlock(&mutex_memoria_placa);
    free(jid_str);
}