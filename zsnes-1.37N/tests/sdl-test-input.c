#define _GNU_SOURCE
#include <SDL.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* One fixed-size pipe write per event, with an acknowledgment on delivery. */
enum { KEY_DOWN = 1, KEY_UP, MOUSE_MOVE, MOUSE_DOWN, MOUSE_UP };
struct command { int32_t action, first, second; };

int SDLCALL SDL_PollEvent(SDL_Event *event)
{
    static int (*poll_event)(SDL_Event *);
    static int input_fd = -1, ack_fd = -1;
    static int end_batch;
    struct command input;

    if (!poll_event) {
        const char *incoming = getenv("ZSNES_TEST_INPUT_FD");
        const char *outgoing = getenv("ZSNES_TEST_ACK_FD");
        poll_event = dlsym(RTLD_NEXT, "SDL_PollEvent");
        if (!poll_event)
            _exit(126);
        if (incoming && outgoing) {
            input_fd = atoi(incoming);
            ack_fd = atoi(outgoing);
        }
    }
    if (input_fd < 0 || !event)
        return poll_event(event);
    if (end_batch) {
        end_batch = 0;
        return 0;
    }

    while (poll_event(event)) {
        if (event->type < SDL_KEYDOWN || event->type > SDL_MOUSEBUTTONUP)
            return 1;
    }
    if (read(input_fd, &input, sizeof input) != (ssize_t)sizeof input)
        return 0;

    memset(event, 0, sizeof *event);
    switch (input.action) {
    case KEY_DOWN:
    case KEY_UP:
        event->key.type = input.action == KEY_DOWN ? SDL_KEYDOWN : SDL_KEYUP;
        event->key.state = input.action == KEY_DOWN ? SDL_PRESSED : SDL_RELEASED;
        event->key.keysym.sym = input.first;
        event->key.keysym.scancode = input.second;
        break;
    case MOUSE_MOVE:
        event->motion.type = SDL_MOUSEMOTION;
        event->motion.x = input.first;
        event->motion.y = input.second;
        break;
    case MOUSE_DOWN:
    case MOUSE_UP:
        event->button.type = input.action == MOUSE_DOWN ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        event->button.state = input.action == MOUSE_DOWN ? SDL_PRESSED : SDL_RELEASED;
        event->button.button = SDL_BUTTON_LEFT;
        event->button.x = input.first;
        event->button.y = input.second;
        break;
    default:
        _exit(125);
    }
    end_batch = 1;
    if (write(ack_fd, "K", 1) != 1)
        _exit(125);
    return 1;
}
