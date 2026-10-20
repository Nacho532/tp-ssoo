#include "administrador_archivos.h"


void crear_memoria_instrucciones_job(int jid, char* nombre_archivo) {
    char* path_base = config_get_string_value(config, "PATH_INSTRUCCIONES");
    char* path_completo = string_from_format("%s%s", path_base, nombre_archivo);
    
    FILE* archivo = fopen(path_completo, "r");
    if (archivo == NULL) {
        log_error(logger, "No se pudo abrir el archivo %s", path_completo);
        free(path_completo);
        return;
    }

    t_list* lista_instrucciones = list_create();
    char* linea = NULL;
    size_t len = 0;

    // Leer archivo línea por línea separadas por '\n'
    while (getline(&linea, &len, archivo) != -1) {
        string_trim(&linea); // Elimina espacios en blanco y el \n final
        if (!string_is_empty(linea)) {
            list_add(lista_instrucciones, string_duplicate(linea));
        }
    }
    /*while (getline(&linea, &len, archivo) != -1) {
        // 1. Duplicamos la línea original que leyó getline
        char* instruccion = string_duplicate(linea);
        
        // 2. Hacemos el trim sobre la copia
        string_trim(&instruccion); 
        
        // 3. Verificamos si tiene contenido
        if (!string_is_empty(instruccion)) {
            // La metemos en la lista. NO liberamos la memoria acá porque 
            // la lista va a guardar este puntero.
            list_add(lista_instrucciones, instruccion);
        } else {
            // Si estaba vacía, la liberamos para no tener memory leaks
            free(instruccion);
        }
    }
    */
    free(linea);
    fclose(archivo);
    free(path_completo);

    char* jid_str = string_itoa(jid);
    dictionary_put(memoria_instrucciones, jid_str, lista_instrucciones);
    free(jid_str);

    log_info(logger, "## JID: %d - Job Creado", jid); 
}

char* obtener_instruccion(int jid, int pc) {
    char* jid_str = string_itoa(jid);
    t_list* instrucciones = dictionary_get(memoria_instrucciones, jid_str);
    free(jid_str);

    if (instrucciones != NULL && pc < list_size(instrucciones)) {
        char* instruccion = list_get(instrucciones, pc);
        log_info(logger, "## JID: %d - Obtener instrucción: %d - Instrucción: %s", jid, pc, instruccion);
        return instruccion;
    }
    
    log_warning(logger, "JID %d no tiene instrucción en PC %d", jid, pc);
    return "EXIT";
}