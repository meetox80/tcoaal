#include "talk.h"

#include <math.h>
#include <string.h>

#include "sound.h"

#define TYPE_MS 26.0

typedef struct {
    Person who;
    const char* key;
    const char* face;
} Line;

#define A ANDREW
#define L ASHLEY
static const Line WELCOME[] = {{L, "3DDh5ShF", "00dfc02ea4ecdd77"}, {0}};
static const Line IMPORTED[] = {{L, "nTDCdL6l", "f3e25bcfc5cece64"}, {A, "Xpp1RsZy", NULL}, {A, "wyn3btbz", "e916b6077d0a55a7"}, {0}};
static const Line DONE[] = {{L, "SrpZZmML", "c61a4be244711b5a"}, {A, "fsNTnb3r", "c1db28987323d0ff"}, {L, "DffhVzgD", "00dfc02ea4ecdd77"}, {0}};
static const Line FAILED[] = {{L, "C7DLKr2S", "9eae4abfe82d5cc2"}, {0}};
static const Line ASHLEY_1[] = {{L, "qdMcn5b2", "bc3f6c4a78c37314"}, {A, "C4VldH01", "6c40e35fcdd385a9"}, {L, "zYS3m2WK", "f3e25bcfc5cece64"}, {0}};
static const Line ASHLEY_2[] = {{L, "jv34wKks", "33b36b3ce42250e3"}, {A, "Q3Drq2ZN", "e916b6077d0a55a7"}, {L, "BVY0249d", "7bf9e1a7b3fc961a"}, {0}};
static const Line ASHLEY_3[] = {{L, "0kJcXC1C", "8437c57e159caae7"}, {A, "ng6TVmhG", "6e679186822ccbb6"}, {0}};
static const Line ASHLEY_4[] = {{L, "150HmXgX", "34b15f34f103954d"}, {0}};
static const Line ANDREW_1[] = {{A, "S09zKGMM", NULL}, {A, "8vMBqY78", "497768a7223062f4"}, {L, "FR8P1xfm", NULL}, {0}};
static const Line ANDREW_2[] = {{A, "08xVnPqM", NULL}, {0}};
static const Line ANDREW_3[] = {{L, "rYS4WcJG", "eea509ea4222d93c"}, {A, "pK06S1qL", "ebb3e15de9e2290a"}, {L, "NYY1gkzY", NULL}, {0}};
static const Line ANDREW_4[] = {{L, "TvZKXZfb", NULL}, {A, "HGmdYhPn", NULL}, {L, "1SQZG6Nn", NULL}, {A, "S09zKGMM", NULL}, {0}};
#undef A
#undef L

static const Line* const ASHLEY_TALKS[4] = {ASHLEY_1, ASHLEY_2, ASHLEY_3, ASHLEY_4};
static const Line* const ANDREW_TALKS[4] = {ANDREW_1, ANDREW_2, ANDREW_3, ANDREW_4};
static const char* const USUAL_FACE[2] = {"38b82c55b3529488", "430dce743b60280b"};
static const int NAME_INK[2] = {2, 1};

static struct {
    Look* look;
    const Line* line;
    char text[1200];
    char wrapped[1300];
    uint8_t tints[1200];
    char name[64];
    SDL_Texture* bust;
    double since, opened;
    int length, lines, whole, clicks[2];
} t;

static void drop_bust(void) {
    SDL_DestroyTexture(t.bust);
    t.bust = NULL;
}

static int load_line(double now) {
    while (t.line->key && !look_line(t.look, t.line->key, NAME_INK[t.line->who], t.text, t.tints, sizeof(t.text))) t.line++;
    if (!t.line->key) {
        talk_stop();
        return 0;
    }
    drop_bust();
    t.bust = look_face(t.look, t.line->face ? t.line->face : USUAL_FACE[t.line->who]);
    look_name(t.look, t.line->who, t.name, sizeof(t.name));
    t.lines = text_wrap(t.text, 28, 700, t.wrapped, sizeof(t.wrapped));
    t.length = text_length(t.wrapped);
    t.since = now;
    t.whole = 0;
    return 1;
}

void talk_start(Look* l, Talk which, double now) {
    if (!l || t.line) return;
    switch (which) {
        case TALK_WELCOME: t.line = WELCOME; break;
        case TALK_IMPORTED: t.line = IMPORTED; break;
        case TALK_DONE: t.line = DONE; break;
        case TALK_FAILED: t.line = FAILED; break;
        case TALK_ASHLEY: t.line = ASHLEY_TALKS[t.clicks[0]++ % 4]; break;
        case TALK_ANDREW: t.line = ANDREW_TALKS[t.clicks[1]++ % 4]; break;
    }
    t.look = l;
    t.opened = now;
    load_line(now);
}

int talk_open(void) { return t.line != NULL; }

void talk_stop(void) {
    drop_bust();
    t.line = NULL;
}

static int typed(double now) { return t.whole ? t.length : SDL_min(t.length, (int)((now - t.since - 120) / TYPE_MS)); }

void talk_next(double now) {
    if (!t.line) return;
    if (typed(now) < t.length) {
        t.whole = 1;
        return;
    }
    sound_play(SND_OK, 0.35f);
    t.line++;
    load_line(now);
}

int talk_draw(double now) {
    if (!t.line) return 0;
    float open = ease_out((float)((now - t.opened) / 200)), in = ease_out((float)((now - t.since) / 220));
    draw_group(open, 0, 0);
    draw_screen(rgb(0, 0.35f));
    draw_shade((Box){-400, 280, VIEW_W + 800, 440}, rgb(0, 0), rgb(0, 0), rgb(0, 0.85f), rgb(0, 0.85f));
    float w, h;
    if (t.bust && SDL_GetTextureSize(t.bust, &w, &h)) {
        float k = 600 / h;
        float x = t.line->who == ANDREW ? 20 : VIEW_W - 20 - w * k;
        draw_group(open * in, 0, (1 - in) * 18);
        draw_image(t.bust, NULL, (Box){x, VIEW_H - h * k, w * k, h * k}, 1);
    }
    draw_group(open, 0, (1 - open) * 20);
    Box box = {248, 526, 783, 178};
    draw_nine(t.look->tex[PIC_STRIP], (Box){249, 306, 783, 166}, 22, 18, 18, 22, box, 1, 1);
    text_draw(t.name, VIEW_W / 2, box.y + 42, 28, t.look->inks[0], ALIGN_CENTER);
    text_block(t.wrapped, t.tints, t.look->inks, VIEW_W / 2, box.y + 78, 28, 34, ALIGN_CENTER, typed(now));
    if (typed(now) >= t.length) {
        float blink = fmodf((float)(now / 1000), 1) < 0.5f ? 1 : 0.2f;
        draw_image(t.look->tex[PIC_SKIN], &(Box){144, 96, 24, 24}, (Box){VIEW_W / 2 - 12, box.y + box.h - 18, 24, 24}, blink);
    }
    draw_group(1, 0, 0);
    return 1;
}
