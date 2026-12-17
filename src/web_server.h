#ifndef WEB_SERVER_H
#define WEB_SERVER_H

void init_web_server();
void web_server_loop();

// --- TAMBAHAN SAKLAR ON-DEMAND ---
void start_web_server();
void stop_web_server();

#endif