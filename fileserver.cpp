#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <dirent.h>

#define PORT 9999
#define WEB_ROOT "./www"  // Корневая директория для файлов
#define BUFFER_SIZE 4096

void print_first_line(char* s);
void handle_request(int client_sock, const char* request);
void send_file(int client_sock, const char* filename);
void send_directory_listing(int client_sock, const char* path);
void send_error(int client_sock, int code, const char* message);
const char* get_content_type(const char* filename);
int is_directory(const char* path);

int main() {
    // Создаем корневую директорию если не существует
    mkdir(WEB_ROOT, 0755);
    
    int server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock == -1) {
        perror("Error create socket");
        exit(1);
    }
    
    // Позволяем повторно использовать адрес
    int opt = 1;
    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(PORT);
    
    if (bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) == -1) {
        perror("error bind");
        exit(2);
    }    
    
    listen(server_sock, 10); // Увеличиваем очередь подключений

    printf("HTTP File Server started at port %d\n", PORT);
    printf("Serving files from: %s\n", WEB_ROOT);
    
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);
    
    while (1) {
        printf("Waiting for connections...\n");
        int client_sock = accept(server_sock, (struct sockaddr*)&client_addr, &addr_len);
        if (client_sock == -1) {
            perror("accept error");
            continue;
        }
    
        char client_info[50];
        snprintf(client_info, sizeof(client_info), "%s:%d", 
                inet_ntoa(client_addr.sin_addr),
                ntohs(client_addr.sin_port)
        );
                
        printf("New connection from %s\n", client_info);
        
        char request[BUFFER_SIZE];
        int bytes_read = read(client_sock, request, sizeof(request)-1);
        if (bytes_read == -1) {
            perror("Error read client data");
            close(client_sock);
            continue;
        } else if (bytes_read == 0) {
            printf("Client %s closed connection\n", client_info);
            close(client_sock);
            continue;
        }                
        
        request[bytes_read] = 0;
        printf("Request from %s: ", client_info);
        print_first_line(request);
        printf("\n");
        
        // Обрабатываем запрос
        handle_request(client_sock, request);
        
        close(client_sock);
        printf("Connection with %s closed\n\n", client_info);
    }

    close(server_sock);
    return 0;
}

void handle_request(int client_sock, const char* request) {
    // Парсим путь из запроса (простая версия)
    if (strncmp(request, "GET ", 4) != 0) {
        send_error(client_sock, 405, "Method Not Allowed");
        return;
    }
    
    const char* path_start = request + 4;
    const char* path_end = strchr(path_start, ' ');
    if (path_end == NULL) {
        send_error(client_sock, 400, "Bad Request");
        return;
    }
    
    // Извлекаем путь
    int path_len = path_end - path_start;
    char path[BUFFER_SIZE];
    strncpy(path, path_start, path_len);
    path[path_len] = '\0';
    
    // Безопасность: защита от directory traversal
    if (strstr(path, "..") != NULL) {
        send_error(client_sock, 403, "Forbidden");
        return;
    }
    
    // Формируем полный путь к файлу
    char full_path[BUFFER_SIZE * 2];
    if (strcmp(path, "/") == 0) {
        snprintf(full_path, sizeof(full_path), "%s/index.html", WEB_ROOT);
    } else {
        snprintf(full_path, sizeof(full_path), "%s%s", WEB_ROOT, path);
    }
    
    printf("Requested path: %s\n", full_path);
    
    // Проверяем существование
    if (access(full_path, F_OK) == -1) {
        send_error(client_sock, 404, "Not Found");
        return;
    }
    
    // Проверяем директория или файл
    if (is_directory(full_path)) {
        // Проверяем есть ли index.html в директории
        char index_path[BUFFER_SIZE * 2];
        snprintf(index_path, sizeof(index_path), "%s/index.html", full_path);
        
        if (access(index_path, F_OK) != -1) {
            send_file(client_sock, index_path);
        } else {
            send_directory_listing(client_sock, full_path);
        }
    } else {
        send_file(client_sock, full_path);
    }
}

void send_file(int client_sock, const char* filename) {
    FILE* file = fopen(filename, "rb");
    if (file == NULL) {
        send_error(client_sock, 500, "Internal Server Error");
        return;
    }
    
    // Получаем размер файла
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    // Отправляем HTTP заголовки
    char headers[BUFFER_SIZE];
    const char* content_type = get_content_type(filename);
    
    snprintf(headers, sizeof(headers),
        "HTTP/1.1 200 OK\r\n"
        "Server: C File Server\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n"
        "\r\n",
        content_type, file_size
    );
    
    write(client_sock, headers, strlen(headers));
    
    // Отправляем содержимое файла
    char buffer[BUFFER_SIZE];
    size_t bytes_read;
    
    while ((bytes_read = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        write(client_sock, buffer, bytes_read);
    }
    
    fclose(file);
    printf("File sent: %s (%ld bytes)\n", filename, file_size);
}

void send_directory_listing(int client_sock, const char* path) {
    DIR* dir = opendir(path);
    if (dir == NULL) {
        send_error(client_sock, 500, "Internal Server Error");
        return;
    }
    
    // Получаем относительный путь (убираем WEB_ROOT из пути)
    const char* relative_path = path;
    if (strncmp(path, WEB_ROOT, strlen(WEB_ROOT)) == 0) {
        relative_path = path + strlen(WEB_ROOT);
        if (*relative_path == '\0') {
            relative_path = "/";
        }
    }
    
    // Начинаем формировать HTML
    char headers[] = 
        "HTTP/1.1 200 OK\r\n"
        "Server: C File Server\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Connection: close\r\n"
        "\r\n";
    
    write(client_sock, headers, strlen(headers));
    
    // HTML шапка
    char html_header[BUFFER_SIZE];
    snprintf(html_header, sizeof(html_header),
        "<!DOCTYPE html>"
        "<html>"
        "<head>"
            "<meta charset=\"utf-8\">"
            "<title>Directory Listing</title>"
            "<style>"
                "body { font-family: Arial, sans-serif; margin: 40px; }"
                "h1 { color: #333; }"
                "ul { list-style: none; padding: 0; }"
                "li { padding: 5px; }"
                "a { text-decoration: none; color: #0066cc; }"
                "a:hover { text-decoration: underline; }"
                ".file { color: #333; }"
                ".dir { color: #009900; font-weight: bold; }"
            "</style>"
        "</head>"
        "<body>"
            "<h1>Directory Listing: %s</h1>"
            "<ul>",
        relative_path
    );
    write(client_sock, html_header, strlen(html_header));
    
    // Добавляем ссылку на родительскую директорию (если не корневая)
    if (strcmp(relative_path, "/") != 0) {
        write(client_sock, "<li><a href=\"../\" class=\"dir\">../</a></li>", 41);
    }
    
    // Перечисляем файлы и папки
    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        
        char item_path[BUFFER_SIZE * 2];
        snprintf(item_path, sizeof(item_path), "%s/%s", path, entry->d_name);
        
        char list_item[BUFFER_SIZE * 2];
        if (is_directory(item_path)) {
            // Для папок: создаем путь relative_path/entry->d_name/
            snprintf(list_item, sizeof(list_item), 
                "<li><a href=\"%s/%s/\" class=\"dir\">📁 %s/</a></li>", 
                relative_path, entry->d_name, entry->d_name);
        } else {
            // Для файлов: создаем путь relative_path/entry->d_name
            snprintf(list_item, sizeof(list_item), 
                "<li><a href=\"%s/%s\" class=\"file\">📄 %s</a></li>", 
                relative_path, entry->d_name, entry->d_name);
        }
        
        write(client_sock, list_item, strlen(list_item));
    }
    
    // HTML подвал
    char html_footer[] = 
            "</ul>"
            "<hr>"
            "<p><small>C File Server - Serving files from %s</small></p>"
        "</body>"
        "</html>";
    
    char final_footer[BUFFER_SIZE];
    snprintf(final_footer, sizeof(final_footer), html_footer, WEB_ROOT);
    write(client_sock, final_footer, strlen(final_footer));
    
    closedir(dir);
    printf("Directory listing sent for: %s\n", relative_path);
}

void send_error(int client_sock, int code, const char* message) {
    char response[BUFFER_SIZE];
    
    snprintf(response, sizeof(response),
        "HTTP/1.1 %d %s\r\n"
        "Server: C File Server\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Connection: close\r\n"
        "\r\n"
        "<!DOCTYPE html>"
        "<html>"
        "<head><meta charset=\"utf-8\"><title>Error %d</title></head>"
        "<body>"
            "<h1>%d - %s</h1>"
            "<p>The server encountered an error while processing your request.</p>"
        "</body>"
        "</html>",
        code, message, code, code, message
    );
    
    write(client_sock, response, strlen(response));
    printf("Error sent: %d %s\n", code, message);
}

const char* get_content_type(const char* filename) {
    const char* ext = strrchr(filename, '.');
    if (ext == NULL) return "application/octet-stream";
    
    if (strcmp(ext, ".html") == 0 || strcmp(ext, ".htm") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0) return "text/css";
    if (strcmp(ext, ".js") == 0) return "application/javascript";
    if (strcmp(ext, ".json") == 0) return "application/json";
    if (strcmp(ext, ".png") == 0) return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".gif") == 0) return "image/gif";
    if (strcmp(ext, ".txt") == 0) return "text/plain";
    if (strcmp(ext, ".pdf") == 0) return "application/pdf";
    
    return "application/octet-stream";
}

int is_directory(const char* path) {
    struct stat path_stat;
    if (stat(path, &path_stat) != 0) return 0;
    return S_ISDIR(path_stat.st_mode);
}

void print_first_line(char* s) {
    while(*s && *s!='\n' && *s!='\r') {
        putchar(*s);
        s++;        
    }
}