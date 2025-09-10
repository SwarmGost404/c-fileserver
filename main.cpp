#include <stdio.h>
#include <stdlib.h>

#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <wait.h>

void print_first_line(char* s);

int main() {
    int port = 9999;
    
    int server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock == -1) {
        perror("Error create socket");
        exit(1);
    }
    
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons( port );
    
    if (bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) == -1) {
        perror("error bind");
        exit(2);
    }    
    
    listen(server_sock, 3);

    printf("Server started at port %d\n", port);
    
    struct sockaddr_in client_addr;
    socklen_t l = sizeof(client_addr);
    
    while (1) {
        puts("Wait for next client...");
        int client_sock = accept(server_sock, (struct sockaddr*)&client_addr, &l);
        if (client_sock == -1) {
            perror("accept error");
            continue;
        }
    
        char who[50];
        snprintf(who, sizeof(who), "%s port %d", 
                inet_ntoa(client_addr.sin_addr),
                ntohs(client_addr.sin_port)
        );
                
        printf("New connection from %s\n", who);
        
        char buf[1000];
        int cnt = read(client_sock, buf, sizeof(buf)-1);
        if(cnt == -1) {
            perror("Error read client data");
            close(client_sock);
            continue;
        } else if (cnt == 0) {
            printf("Got 0 bytes! Maybe client suddenly closed connection. We close too\n");
            close(client_sock);
            continue;
        }                
        
        buf[cnt] = 0;
        printf("Client request len=%d bytes: ", cnt);
        print_first_line(buf);
        putchar('\n');

        char fix_ans[] = "HTTP/1.0 200 OK\n"
               "Server: handmade a.out\n"
               "Content-Type: text/html; charset=utf-8\n"
               // for download dialog
               //"Content-Disposition: attachment; filename=\"файл.html\"\n"
               "Connection: close\n";               
        
        write(client_sock, fix_ans, sizeof(fix_ans)-1);    
        
        char wbuf[1100];
        cnt = snprintf(wbuf, sizeof(wbuf), 
               "<html>"
               "<head>"
                   "<meta charset=\"utf-8\">"
               "</head>"
               "<body>"
                    "<h1>hello word!</h1>"
                   "<pre>"
                   "%s"
                   "</pre>"
               "</body>"
               "</html>"
               , buf);
         
        char lbuf[30];
        int l = snprintf(lbuf, sizeof(lbuf), "Content-Length: %d\n\n", cnt);
        write(client_sock, lbuf, l);
        write(client_sock, wbuf, cnt);
        
        close(client_sock);
    };

    // never;
    close(server_sock);

    return 0;
}

void print_first_line(char* s) {
    while(*s && *s!='\n' && *s!='\r') {
        putchar(*s);
        s++;        
    }
}