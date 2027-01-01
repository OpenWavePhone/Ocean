/* screen.c: uses a shell that runs without a display, through the plugins "vnc" and "tuiotouch" of Qt.
     screen nudge                      moves the pointer in the corner: the shell may not draw without someone watching
     screen click X Y, screen key N    with the mouse, and a key of X11's numbers
     screen tap X Y                    with a finger
     screen shows COLOR X Y [X Y...]   waits until all these places have this color, up to 20 seconds
     screen save FILE                  the picture, as PPM */
#include <arpa/inet.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum { VNC_PORT = 5900, TOUCH_PORT = 3333 };
static int viewer = -1, width, height;
static uint32_t *picture;

static _Noreturn void fail(const char *text)
{
    fprintf(stderr, "screen: %s\n", text);
    exit(1);
}

static void rest(int milliseconds) { nanosleep(&(struct timespec){milliseconds / 1000, milliseconds % 1000 * 1000000L}, NULL); }

static void give(const void *data, size_t size)
{
    if (send(viewer, data, size, MSG_NOSIGNAL) != (ssize_t)size) fail("the shell closed the connection");
}

static void pointer(int x, int y, int buttons)
{
    give((uint8_t[]){5, (uint8_t)buttons, (uint8_t)(x >> 8), (uint8_t)x, (uint8_t)(y >> 8), (uint8_t)y}, 6);
}

static void nudge(void)
{
    pointer(1, 1, 0);
    pointer(2, 2, 0);
}

/* An idle shell can leave the end of an answer unsent, so this moves the pointer while it waits. Not before the connection is set up. */
static void take(void *data, size_t size, int may_nudge)
{
    uint8_t *to = data;
    for (int waited = 0; size;) {
        struct pollfd file = {.fd = viewer, .events = POLLIN};
        if (poll(&file, 1, 300) == 0) {
            if (++waited > 100) fail("the shell doesn't answer");
            if (may_nudge) nudge();
            continue;
        }
        ssize_t count = read(viewer, to, size);
        if (count <= 0) fail("the shell closed the connection");
        to += count;
        size -= (size_t)count;
    }
}

static unsigned number(const uint8_t *at, int bytes)
{
    unsigned value = 0;
    while (bytes--) value = value << 8 | *at++;
    return value;
}

/* The protocol of VNC, version 3.3 */
static void connect_viewer(void)
{
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons(VNC_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    uint8_t data[20], set_format[20] = {0}, name;
    viewer = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (connect(viewer, (struct sockaddr *)&address, sizeof(address))) fail("the shell doesn't listen");
    take(data, 12, 0);
    give("RFB 003.003\n", 12);
    take(data, 4, 0);
    if (number(data, 4) != 1) fail("the shell wants a password");
    give("\1", 1);
    take(data, 20, 0);
    width = (int)number(data, 2);
    height = (int)number(data + 2, 2);
    if (data[4] != 32) fail("the shell doesn't use 32 bits for a pixel");
    memcpy(set_format + 4, data + 4, 16);
    take(data, 4, 0);
    for (unsigned left = number(data, 4); left; left--) take(&name, 1, 0);
    /* Qt only knows the format of the pixels after a viewer chose one. */
    give(set_format, sizeof(set_format));
    give((uint8_t[]){2, 0, 0, 1, 0, 0, 0, 0}, 8);
}

static void look(void)
{
    uint8_t data[12];
    picture = realloc(picture, (size_t)width * (size_t)height * 4);
    if (!picture) fail("not enough memory");
    give((uint8_t[]){3, 0, 0, 0, 0, 0, (uint8_t)(width >> 8), (uint8_t)width, (uint8_t)(height >> 8), (uint8_t)height}, 10);
    take(data, 4, 1);
    if (data[0]) fail("the shell answers something else than a picture");
    for (unsigned left = number(data + 2, 2); left; left--) {
        take(data, 12, 1);
        unsigned x = number(data, 2), y = number(data + 2, 2), columns = number(data + 4, 2), rows = number(data + 6, 2);
        if (number(data + 8, 4) || x + columns > (unsigned)width || y + rows > (unsigned)height) fail("the shell sends a wrong picture");
        for (unsigned row = 0; row < rows; row++) take(picture + (y + row) * (unsigned)width + x, columns * 4, 1);
    }
}

static int shows(uint32_t color, int count, char **places)
{
    for (int tries = 0;; tries++) {
        int wrong = -1;
        uint32_t other = 0;
        look();
        for (int i = 0; i + 1 < count && wrong < 0; i += 2) {
            int x = atoi(places[i]), y = atoi(places[i + 1]);
            if (x < 0 || x >= width || y < 0 || y >= height) fail("this place isn't on the screen");
            other = picture[y * width + x] & 0xffffff;
            if (other != color) wrong = i;
        }
        if (wrong < 0) return 0;
        if (tries == 40) {
            fprintf(stderr, "screen: %s,%s has the color %06x\n", places[wrong], places[wrong + 1], other);
            return 1;
        }
        rest(500);
    }
}

static int save(const char *path)
{
    FILE *file = fopen(path, "wb");
    if (!file) fail("can't write the picture");
    look();
    fprintf(file, "P6\n%d %d\n255\n", width, height);
    for (int i = 0; i < width * height; i++) fwrite((uint8_t[]){(uint8_t)(picture[i] >> 16), (uint8_t)(picture[i] >> 8), (uint8_t)picture[i]}, 3, 1, file);
    return fclose(file) ? 1 : 0;
}

/* One frame of TUIO 1.1, which tuiotouch reads: with a finger at this place, or without one */
typedef struct { uint8_t data[256]; size_t size; } Message;

static void add_text(Message *to, const char *text)
{
    strcpy((char *)to->data + to->size, text);
    to->size += (strlen(text) / 4 + 1) * 4;
}

static void add_number(Message *to, uint32_t value)
{
    value = htonl(value);
    memcpy(to->data + to->size, &value, 4);
    to->size += 4;
}

static void add_fraction(Message *to, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, 4);
    add_number(to, bits);
}

static Message part(const char *types, const char *name)
{
    Message new = {.size = 0};
    add_text(&new, "/tuio/2Dcur");
    add_text(&new, types);
    add_text(&new, name);
    return new;
}

static void add_part(Message *to, const Message *other)
{
    add_number(to, (uint32_t)other->size);
    memcpy(to->data + to->size, other->data, other->size);
    to->size += other->size;
}

static void touch(int finger, float x, float y, uint32_t frame)
{
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons(TOUCH_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    Message all = {.size = 0}, alive = part(finger ? ",si" : ",s", "alive"), end = part(",si", "fseq");
    int out = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    add_text(&all, "#bundle");
    add_number(&all, 0);
    add_number(&all, 1);
    if (finger) add_number(&alive, 1);
    add_part(&all, &alive);
    if (finger) {
        Message place = part(",sifffff", "set");
        add_number(&place, 1);
        add_fraction(&place, x / (float)width);
        add_fraction(&place, y / (float)height);
        for (int i = 0; i < 3; i++) add_fraction(&place, 0);
        add_part(&all, &place);
    }
    add_number(&end, frame);
    add_part(&all, &end);
    if (sendto(out, all.data, all.size, 0, (struct sockaddr *)&address, sizeof(address)) < 0) fail("can't touch the screen");
    close(out);
}

int main(int argc, char **argv)
{
    const char *word = argc > 1 ? argv[1] : "";
    int result = 0, one = argc > 2 ? atoi(argv[2]) : 0, two = argc > 3 ? atoi(argv[3]) : 0;
    if (!strcmp(word, "nudge") && argc == 2) {
        connect_viewer();
        nudge();
    } else if (!strcmp(word, "click") && argc == 4) {
        connect_viewer();
        for (int pressed = 0; pressed < 3; pressed++) {
            pointer(one, two, pressed == 1);
            rest(300);
        }
    } else if (!strcmp(word, "key") && argc == 3) {
        connect_viewer();
        for (uint8_t down = 1; down < 2; down--) {
            give((uint8_t[]){4, down, 0, 0, (uint8_t)(one >> 24), (uint8_t)(one >> 16), (uint8_t)(one >> 8), (uint8_t)one}, 8);
            rest(200);
        }
    } else if (!strcmp(word, "tap") && argc == 4) {
        connect_viewer();
        touch(1, (float)one, (float)two, 1);
        rest(500);
        touch(0, 0, 0, 2);
    } else if (!strcmp(word, "shows") && argc > 4 && argc % 2) {
        connect_viewer();
        result = shows((uint32_t)strtoul(argv[2], NULL, 16), argc - 3, argv + 3);
    } else if (!strcmp(word, "save") && argc == 3) {
        connect_viewer();
        result = save(argv[2]);
    } else fail("usage: screen nudge | click X Y | key N | tap X Y | shows COLOR X Y [X Y...] | save FILE");
    rest(100); /* The shell forgets what it hasn't read yet when the connection ends. */
    return result;
}
