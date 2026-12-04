#ifndef MESSAGE_H
#define MESSAGE_H

void handle_message(FILE *rsp, char *message);
bool message_response_is_deferred(FILE *rsp);
typedef void (*message_response_completion)(void *, bool, const char *);
bool message_response_attach_completion(FILE *rsp, message_response_completion done, void *context);
bool message_loop_begin(char *socket_path);

#endif
