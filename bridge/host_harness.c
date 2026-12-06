/**
 * \file host_harness.c
 * \brief Drives the bridge from a key script, without Android.
 *
 * usage: narsil_host <lib_dir> <data_dir> [token...]
 * (NARSIL_PLAYER selects the savefile name; default "Harness".)
 *
 * Tokens run in order; after each key token the harness waits for the game
 * to block on input again:
 *   @esc @enter @tab @bs @up @down @left @right   special keys
 *   ^x                                            control-x
 *   @tap=X,Y @hold=X,Y                            left / right mouse press on a cell
 *   @tap@DX,DY                                    tap relative to the player's '@'
 *   @anim                                         play a test bolt, hit and blast; print how many animation frames were published
 *   @where                                        print the player's screen position
 *   @prompt                                       print the open native prompt
 *   @act=N                                        native action (enum nb_action)
 *   @inspect@DX,DY @look                          native inspect (relative) / look list
 *   @text=TEXT                                    answer a text prompt
 *   @info                                         print the latest info (e.g. after @act=20, the character)
 *   @details=0|1                                  the extra item details option
 *   @ego                                          a known short sword of Hador's House into the pack
 *   @chest, @trapchest, @pile                     drop a locked chest, a trapped one, or a pile of four under the player
 *   @skeleton @rage                               an unsearched orc skeleton underfoot / the player rages
 *   @orc                                          an awake orc soldier beside the player, its defence known, targeted
 *   @arrows                                       twenty plain arrows into the pack
 *   @hurt                                         the player down to 1 hitpoint and no voice
 *   @bow                                          a shortbow in hand and twenty arrows in the first quiver
 *   @walls                                        counts of '#' cells in the map by background mode (0 none, 1 solid, 2 shaded)
 *   @sword                                        a plain sword (a property still to find) on every open grid beside the player
 *   @ctx                                          print the context flags
 *   @answer=N                                     answer any native prompt (see nb_answer)
 *   @aim@DX,DY                                    answer an aim prompt with a grid relative to the player
 *   @messages                                     print the recent message log
 *   @pick=N                                       answer an item prompt (-1 cancels)
 *   @map                                          print the native map around the player
 *   @walk=D @run=D                                native step / run in keypad direction D
 *   @runreport                                    print the latest run: runs ended, its steps, why it stopped
 *   @preview@DX,DY @travel@DX,DY                  native path preview / travel, relative to player grid
 *   @dump                                         print the current frame
 *   @fuzz=SEED,N                                  N random inputs, checking the game never hangs
 *   @crash @crashreport                           raise SIGSEGV (set NARSIL_CRASH_TEST=1 so the bridge's handler is installed) / print and delete crash.txt
 *   @save                                         request a save and wait for it
 *   @save-async                                   request a save; it runs at the next safe point
 *   @promptfile=PATH @infofile=PATH               write the open prompt / info exactly as the app receives it
 *                                                 ("<kind>\n<text>" / the info text), for the app's JVM tests
 *   @expect=TEXT                                  fail unless TEXT is on screen
 *   anything else                                 typed literally
 */
#include "narsil_bridge.h"
#include <unistd.h>

#include "ui-event.h"

#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { WAIT_MS = 30000 };

static void log_stderr(const char *msg)
{
	fprintf(stderr, "[narsil] %s\n", msg);
}

static int32_t *frame_buf(void)
{
	static int32_t *buf;
	if (!buf) buf = malloc(sizeof(int32_t) * 2u * (size_t)nb_cols() * (size_t)nb_rows());
	return buf;
}

/* Renders the frame as UTF-8 lines into `out`. */
static void render(char *out, size_t cap)
{
	int cx, cy;
	bool vis;
	int32_t *const cells = frame_buf();
	nb_snapshot(cells, 2u * (size_t)nb_cols() * (size_t)nb_rows(), &cx, &cy, &vis);

	size_t len = 0;
	for (int y = 0; y < nb_rows(); y++) {
		for (int x = 0; x < nb_cols(); x++) {
			const int32_t cp = cells[2 * (y * nb_cols() + x)];
			char u[8];
			const int n = cp < 0x80 ? snprintf(u, sizeof(u), "%c", cp >= 32 ? (char)cp : '?')
				: snprintf(u, sizeof(u), "%lc", (wint_t)cp);
			if (len + (size_t)n + 2 < cap) { memcpy(out + len, u, (size_t)n); len += (size_t)n; }
		}
		if (len + 2 < cap) out[len++] = '\n';
	}
	out[len] = '\0';
}

static void dump(void)
{
	static char text[1 << 16];
	render(text, sizeof(text));
	printf("---- frame %llu ----\n%s", (unsigned long long)nb_generation(), text);
	fflush(stdout);
}

/* The text may land a frame after the game blocks for input (a redraw after loading): look for up to 2 s. */
static bool expect(const char *needle)
{
	static char text[1 << 16];
	for (int ms = 0; ms <= 2000; ms += 20) {
		render(text, sizeof(text));
		if (strstr(text, needle)) return true;
		nanosleep(&(struct timespec){ .tv_nsec = 20000000 }, NULL);
	}
	return false;
}

/* Screen position of the player glyph, searching below the message line. */
static bool find_player(int *px, int *py)
{
	int cx, cy;
	bool vis;
	int32_t *const cells = frame_buf();
	nb_snapshot(cells, 2u * (size_t)nb_cols() * (size_t)nb_rows(), &cx, &cy, &vis);
	for (int y = 1; y < nb_rows() - 1; y++)
		for (int x = 13; x < nb_cols(); x++)
			if (cells[2 * (y * nb_cols() + x)] == '@') { *px = x; *py = y; return true; }
	return false;
}

static const struct { const char *name; uint32_t code; } specials[] = {
	{ "@esc", ESCAPE }, { "@enter", KC_ENTER }, { "@tab", KC_TAB },
	{ "@bs", KC_BACKSPACE }, { "@up", ARROW_UP }, { "@down", ARROW_DOWN },
	{ "@left", ARROW_LEFT }, { "@right", ARROW_RIGHT },
};

static bool settle(void)
{
	if (nb_wait_for_input(WAIT_MS)) return true;
	fprintf(stderr, "timeout waiting for input\n");
	return false;
}

static const char *data_dir;

/* Back at input, or parked at a native prompt (which does not read keys, so queued keys cannot be consumed). */
static bool settle_or_prompt(void)
{
	static char text[NB_PROMPT_CAP];
	for (int ms = 0; ms < WAIT_MS; ms += 50) {
		if (nb_wait_for_input(50)) return true;
		if (nb_prompt(text, sizeof(text)) != NB_PROMPT_NONE) return true;
	}
	fprintf(stderr, "timeout waiting for input\n");
	return false;
}

/* A poem screen (EVENT_POEM) is open: the terminal's "any key" is its Continue. */
static bool poem_open(void)
{
	static char text[NB_PROMPT_CAP];
	return nb_prompt(text, sizeof(text)) == NB_PROMPT_SCREEN && strncmp(text, "Screen\tpoem\t", 12) == 0;
}

/* xorshift64*: a seeded, reproducible stream. */
static uint64_t fuzz_next(uint64_t *const st)
{
	*st ^= *st >> 12; *st ^= *st << 25; *st ^= *st >> 27;
	return *st * 2685821657736338717ull;
}

/*
 * @fuzz=SEED,N: N random inputs (keys, taps, long presses, native actions and answers), waiting for the game
 * to come back to input after each.  Fails if the game hangs; the sanitizers catch the rest.  Stops quietly
 * when the character dies or the game quits.  ^X, Q and ^C (quit, suicide) are left out.
 */
static int fuzz(const char *args)
{
	unsigned long long seed = 1, n = 1000;
	sscanf(args, "%llu,%llu", &seed, &n);
	uint64_t st = seed * 0x9E3779B97F4A7C15ull | 1;
	static const char *const text[] = { "x", "Hador", "", "a long name that goes past the usual limit of the field" };
	for (unsigned long long i = 0; i < n && nb_state() != NB_EXITED; i++) {
		const uint64_t r = fuzz_next(&st) >> 11;
		const unsigned kind = (unsigned)(r % 100);
		const uint64_t v = r / 100;
		if (getenv("FUZZ_TRACE")) fprintf(stderr, "fuzz %llu: kind %u v %llu\n", i, kind, (unsigned long long)v);
		if (kind < 45) {
			uint32_t code = 0x20 + (uint32_t)(v % 95);
			if (code == 'Q') code = 'q';
			nb_push_key(code, 0);
		} else if (kind < 52) {
			nb_push_key(specials[v % (sizeof(specials) / sizeof(specials[0]))].code, 0);
		} else if (kind < 56) {
			const uint32_t ctrl = 1 + (uint32_t)(v % 26);
			if (ctrl != 'X' - '@' && ctrl != 'C' - '@') nb_push_key(ctrl, KC_MOD_CONTROL);
		} else if (kind < 70) {
			nb_push_mouse((int)(v % 80), (int)((v / 80) % 24), 1 + (int)((v / 2000) % 2), 0);
		} else if (kind < 82) {
			if (v % 3 == 0) nb_request_action_at(v % 2 ? NB_ACT_FIRE_NEAREST : NB_ACT_THROW_NEAREST, (int)((v / 7) % 80), (int)((v / 700) % 24));
			else nb_request_action((enum nb_action)(v % NB_ACT_COUNT));
		} else if (kind < 92) {
			nb_answer((int32_t)(v % 40) - 3);
		} else if (kind < 96) {
			nb_answer_item((int)(v % 24) - 1);
		} else {
			nb_answer_text(text[v % (sizeof(text) / sizeof(text[0]))]);
		}
		if (!settle_or_prompt()) { fprintf(stderr, "fuzz: hung at step %llu (seed %llu)\n", i, seed); dump(); if (getenv("FUZZ_HOLD")) sleep(40); return 1; }
	}
	return 0;
}

static int run_token(const char *tok)
{
	for (size_t i = 0; i < sizeof(specials) / sizeof(specials[0]); i++)
		if (strcmp(tok, specials[i].name) == 0) {
			if (poem_open()) nb_answer(-1);	/* the terminal's "any key" */
			else nb_push_key(specials[i].code, 0);
			return settle() ? 0 : 1;
		}
	if (strcmp(tok, "@dump") == 0) { dump(); return 0; }
	if (strncmp(tok, "@fuzz=", 6) == 0) return fuzz(tok + 6);
	if (strcmp(tok, "@crash") == 0) { nb_crash_for_test(); return 0; }
	if (strcmp(tok, "@crashreport") == 0) {
		char text[4096];
		printf("crashreport: %s\n%s", nb_crash_report(data_dir, text, sizeof(text)) ? "yes" : "none", text);
		return 0;
	}
	if (strcmp(tok, "@save") == 0) {
		const uint64_t before = nb_save_count();
		nb_request_save();
		/* Behind an open prompt the game already counts as idle, so wait for the save itself. */
		for (int ms = 0; nb_save_count() == before; ms += 5) {
			if (ms > WAIT_MS) { fprintf(stderr, "save did not complete\n"); return 1; }
			nanosleep(&(struct timespec){ .tv_nsec = 5000000 }, NULL);
		}
		return settle() ? 0 : 1;
	}
	int mx, my;
	char tail;
	if (sscanf(tok, "@tap=%d,%d%c", &mx, &my, &tail) == 2) {
		nb_push_mouse(mx, my, 1, 0);
		return settle() ? 0 : 1;
	}
	if (sscanf(tok, "@tap@%d,%d%c", &mx, &my, &tail) == 2) {
		int px, py;
		if (!find_player(&px, &py)) { fprintf(stderr, "no @ on screen\n"); return 1; }
		printf("tap @(%d,%d)%+d%+d\n", px, py, mx, my);
		nb_push_mouse(px + mx, py + my, 1, 0);
		return settle() ? 0 : 1;
	}
	if (sscanf(tok, "@preview@%d,%d%c", &mx, &my, &tail) == 2
			|| sscanf(tok, "@travel@%d,%d%c", &mx, &my, &tail) == 2) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		if (!meta[NB_META_AT_PROMPT]) { fprintf(stderr, "%s: not at prompt\n", tok); return 1; }
		const int gx = meta[NB_META_PLAYER_X] + mx, gy = meta[NB_META_PLAYER_Y] + my;
		const bool travel = tok[1] == 't';
		if (travel) nb_request_travel(gx, gy); else nb_request_preview(gx, gy);
		if (!settle()) return 1;
		int32_t xy[2 * 600];
		const size_t n = nb_path(xy, 600);
		nb_map_snapshot(meta, NULL, 0);
		printf("%s -> (%d,%d): path=%zu player now (%d,%d)\n", travel ? "travel" : "preview",
			gx, gy, n ? n - 1 : 0, meta[NB_META_PLAYER_X], meta[NB_META_PLAYER_Y]);
		return 0;
	}
	if (sscanf(tok, "@walk=%d%c", &mx, &tail) == 1 || sscanf(tok, "@run=%d%c", &mx, &tail) == 1) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		const int x0 = meta[NB_META_PLAYER_X], y0 = meta[NB_META_PLAYER_Y];
		nb_request_move(mx, tok[1] == 'r');
		if (!settle()) return 1;
		nb_map_snapshot(meta, NULL, 0);
		printf("%s %d: moved %d\n", tok[1] == 'r' ? "run" : "walk", mx,
			abs(meta[NB_META_PLAYER_X] - x0) > abs(meta[NB_META_PLAYER_Y] - y0) ? abs(meta[NB_META_PLAYER_X] - x0) : abs(meta[NB_META_PLAYER_Y] - y0));
		return 0;
	}
	if (sscanf(tok, "@automore=%d%c", &mx, &tail) == 1) {
		nb_set_auto_more(mx != 0);
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@prompt") == 0) {
		static char text[NB_PROMPT_CAP];
		const enum nb_prompt_kind kind = nb_prompt(text, sizeof(text));
		printf("prompt kind=%d\n", (int)kind);
		if (nb_panel_tab() >= 0) printf("panel tab=%d\n", nb_panel_tab());
		printf("%s", text);
		return 0;
	}
	if (sscanf(tok, "@aim@%d,%d%c", &mx, &my, &tail) == 2) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		const int gx = meta[NB_META_PLAYER_X] + mx, gy = meta[NB_META_PLAYER_Y] + my;
		printf("aim at (%d,%d)\n", gx, gy);
		nb_answer(NB_AIM_GRID_BASE + gy * NB_AIM_GRID_STRIDE + gx);
		return settle() ? 0 : 1;
	}
	if (sscanf(tok, "@act=%d%c", &mx, &tail) == 1) {
		nb_request_action((enum nb_action)mx);
		return settle() ? 0 : 1;
	}
	if (strncmp(tok, "@text=", 6) == 0) {
		nb_answer_text(tok + 6);
		return settle() ? 0 : 1;
	}
	if (strncmp(tok, "@gameseed=", 10) == 0) {
		nb_test_game_seed((uint32_t)strtoul(tok + 10, NULL, 10));
		return 0;
	}
	if (strcmp(tok, "@anim") == 0) {
		nb_test_anim();
		const bool ok = settle();
		printf("animframes=%d\n", nb_test_anim_frames());
		return ok ? 0 : 1;
	}
	if (strncmp(tok, "@depth=", 7) == 0) {
		nb_test_depth(atoi(tok + 7));
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@mindepth") == 0) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		printf("depth %d min %d\n", meta[NB_META_DEPTH], meta[NB_META_MIN_DEPTH]);
		return 0;
	}
	if (strcmp(tok, "@forges") == 0) {
		int fixed, depth;
		const int n = nb_test_forges(&fixed, &depth);
		printf("forges %d fixed %d depth %d\n", n, fixed, depth);
		return 0;
	}
	if (sscanf(tok, "@msgt=%d%c", &mx, &tail) == 1) {
		nb_test_message(mx);
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@runreport") == 0) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		printf("runreport %d %d %d\n", meta[NB_META_RUN_SEQ], meta[NB_META_RUN_STEPS], meta[NB_META_RUN_STOP]);
		return 0;
	}
	if (strcmp(tok, "@feel") == 0) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		printf("feel %d %d\n", meta[NB_META_FEEL_SEQ], meta[NB_META_FEEL_BITS]);
		return 0;
	}
	if (strcmp(tok, "@die") == 0) {
		nb_test_die();
		return settle() ? 0 : 1;
	}
	if (strncmp(tok, "@promptfile=", 12) == 0 || strncmp(tok, "@infofile=", 10) == 0) {
		static char text[NB_PROMPT_CAP];
		const bool is_prompt = tok[1] == 'p';
		FILE *const f = fopen(strchr(tok, '=') + 1, "w");
		if (!f) { fprintf(stderr, "cannot write %s\n", tok); return 1; }
		if (is_prompt) {
			const enum nb_prompt_kind kind = nb_prompt(text, sizeof(text));
			fprintf(f, "%d\n%s", (int)kind, text);
		} else {
			nb_info(text, sizeof(text));
			fputs(text, f);
		}
		fclose(f);
		return 0;
	}
	if (strcmp(tok, "@info") == 0) {
		static char text[32 * 1024];
		nb_info(text, sizeof(text));
		printf("%s", text);
		return 0;
	}
	if (sscanf(tok, "@inspect@%d,%d%c", &mx, &my, &tail) == 2 || strcmp(tok, "@look") == 0 || strcmp(tok, "@lookm") == 0) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		const uint64_t before = nb_info_generation();
		if (strcmp(tok, "@lookm") == 0) nb_request_look_monsters();
		else if (tok[1] == 'l') nb_request_look_list();
		else nb_request_inspect(meta[NB_META_PLAYER_X] + mx, meta[NB_META_PLAYER_Y] + my);
		if (!settle()) return 1;
		static char text[32 * 1024];
		nb_info(text, sizeof(text));
		printf("info (gen moved=%d):\n%s", nb_info_generation() != before, text);
		return 0;
	}
	if (strcmp(tok, "@chest") == 0 || strcmp(tok, "@trapchest") == 0 || strcmp(tok, "@pile") == 0
		|| strcmp(tok, "@ego") == 0 || strcmp(tok, "@specials") == 0 || strcmp(tok, "@skeleton") == 0 || strcmp(tok, "@orc") == 0
		|| strcmp(tok, "@potion") == 0 || strcmp(tok, "@rage") == 0 || strcmp(tok, "@arrows") == 0 || strcmp(tok, "@hurt") == 0 || strcmp(tok, "@sword") == 0 || strcmp(tok, "@bow") == 0) {
		nb_test_chest(strcmp(tok, "@potion") == 0 ? 12 : strcmp(tok, "@bow") == 0 ? 11 : strcmp(tok, "@sword") == 0 ? 10 : strcmp(tok, "@hurt") == 0 ? 9 : strcmp(tok, "@arrows") == 0 ? 8 : strcmp(tok, "@orc") == 0 ? 7 : strcmp(tok, "@rage") == 0 ? 6 : strcmp(tok, "@skeleton") == 0 ? 5 : strcmp(tok, "@specials") == 0 ? 4 : strcmp(tok, "@ego") == 0 ? 3 : tok[1] == 'c' ? 0 : tok[1] == 't' ? 1 : 2);
		return settle() ? 0 : 1;
	}
	if (sscanf(tok, "@details=%d%c", &mx, &tail) == 1) {
		nb_set_item_details(mx != 0);
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@ctx") == 0) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		printf("context=0x%x\nthreats=%d light=%d hp=%d/%d\nautomore=%d\n", (unsigned)meta[NB_META_CONTEXT], meta[NB_META_THREATS], meta[NB_META_LIGHT_TURNS], meta[NB_META_HP], meta[NB_META_MAX_HP], meta[NB_META_AUTO_MORE]);
		return 0;
	}
	if (sscanf(tok, "@answer=%d%c", &mx, &tail) == 1) {
		nb_answer(mx);
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@messages") == 0) {
		static char text[NB_MESSAGES_CAP];
		nb_messages(text, sizeof(text));
		printf("messages:\n%s", text);
		for (const unsigned char *p = (const unsigned char *)text; *p; p++)
			if (*p >= 0x80) printf("non-ascii byte 0x%02x at %ld (next 0x%02x)\n", *p, (long)(p - (const unsigned char *)text), p[1]);
		return 0;
	}
	if (sscanf(tok, "@pick=%d%c", &mx, &tail) == 1) {
		nb_answer_item(mx);
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@walls") == 0) {
		/* How the walls in the map are filled: counts of '#' cells by background mode (0 none, 1 same as the glyph, 2 shaded). */
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		const size_t w = (size_t)meta[NB_META_WIDTH], h = (size_t)meta[NB_META_HEIGHT];
		int32_t *const cells = malloc(sizeof(int32_t) * NB_MAP_CELL_INTS * w * h);
		nb_map_snapshot(meta, cells, NB_MAP_CELL_INTS * w * h);
		int by_mode[4] = { 0, 0, 0, 0 };
		for (size_t i = 0; i < w * h; i++)
			if (cells[NB_MAP_CELL_INTS * i] == '#') by_mode[(cells[NB_MAP_CELL_INTS * i + 1] / 256) & 3]++;
		printf("walls bg0=%d bg1=%d bg2=%d\n", by_mode[0], by_mode[1], by_mode[2]);
		free(cells);
		return 0;
	}
	if (strcmp(tok, "@map") == 0) {
		int32_t meta[NB_META_COUNT];
		nb_map_snapshot(meta, NULL, 0);
		const size_t w = (size_t)meta[NB_META_WIDTH], h = (size_t)meta[NB_META_HEIGHT];
		int32_t *const cells = malloc(sizeof(int32_t) * NB_MAP_CELL_INTS * w * h);
		nb_map_snapshot(meta, cells, NB_MAP_CELL_INTS * w * h);
		printf("map %zux%zu player (%d,%d) hp %d/%d voice %d/%d depth %d mode=%d prompt=%d\n",
			w, h, meta[NB_META_PLAYER_X], meta[NB_META_PLAYER_Y], meta[NB_META_HP],
			meta[NB_META_MAX_HP], meta[NB_META_VOICE], meta[NB_META_MAX_VOICE],
			meta[NB_META_DEPTH], meta[NB_META_MAP_MODE], meta[NB_META_AT_PROMPT]);
		const int px = meta[NB_META_PLAYER_X], py = meta[NB_META_PLAYER_Y];
		for (int y = py - 6; y <= py + 6; y++) {
			for (int x = px - 20; x <= px + 20; x++) {
				const bool in = x >= 0 && y >= 0 && (size_t)x < w && (size_t)y < h;
				const int32_t cp = in ? cells[NB_MAP_CELL_INTS * ((size_t)y * w + (size_t)x)] : ' ';
				putchar(cp >= 32 && cp < 127 ? (int)cp : '?');
			}
			putchar('\n');
		}
		const bool on_map = px >= 0 && py >= 0 && (size_t)px < w && (size_t)py < h;
		const int32_t tile = on_map ? cells[NB_MAP_CELL_INTS * ((size_t)py * w + (size_t)px) + 2] : -1;
		const int32_t bg = on_map ? cells[NB_MAP_CELL_INTS * ((size_t)py * w + (size_t)px) + 3] : -1;
		printf("player tile %d,%d\n", tile < 0 ? -1 : tile >> 8, tile < 0 ? -1 : tile & 0xFF);
		printf("player terrain tile %d,%d overlays %d,%d\n", bg < 0 ? -1 : bg >> 8, bg < 0 ? -1 : bg & 0xFF,
			meta[NB_META_TILE_ALERT], meta[NB_META_TILE_GLOW]);
		for (int dir = 1; dir <= 9 && on_map; dir++) {
			const int nx = px + ((dir - 1) % 3) - 1, ny = py + 1 - ((dir - 1) / 3);
			if (dir == 5 || nx < 0 || ny < 0 || (size_t)nx >= w || (size_t)ny >= h) continue;
			const int32_t *c = cells + NB_MAP_CELL_INTS * ((size_t)ny * w + (size_t)nx);
			if (c[0] == (int32_t)'!') printf("potion glyph at dir %d tile %d,%d terrain %d,%d\n", dir, c[2] < 0 ? -1 : c[2] >> 8, c[2] < 0 ? -1 : c[2] & 0xFF, c[3] < 0 ? -1 : c[3] >> 8, c[3] < 0 ? -1 : c[3] & 0xFF);
		}
		const int32_t tile_flags = on_map ? cells[NB_MAP_CELL_INTS * ((size_t)py * w + (size_t)px) + 4] : 0;
		if (tile_flags) printf("player tile flags %d\n", tile_flags);  /* only when set: the NarSil baseline predates it */
		free(cells);
		return 0;
	}
	if (strcmp(tok, "@pinexpanded") == 0) {
		/* Pins the pack's expanded item (its "#K \t kind" line) as the only quick slot. */
		static char text[NB_PROMPT_CAP];
		(void)nb_prompt(text, sizeof(text));
		const char *const k = strstr(text, "\n#K\t");
		if (!k) { fprintf(stderr, "no #K line in the prompt\n"); return 1; }
		const int32_t kind = (int32_t)atoi(k + 4);
		nb_set_quick_kinds(&kind, 1);
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@quick") == 0) {
		char text[NB_QUICK_MAX * 96];
		nb_quick_slots(text, sizeof(text));
		printf("quick:\n%s", text);
		return 0;
	}
	if (strcmp(tok, "@usequick") == 0) {
		char text[NB_QUICK_MAX * 96];
		nb_quick_slots(text, sizeof(text));
		if (!text[0]) { fprintf(stderr, "no quick slots\n"); return 1; }
		nb_request_use_kind(atoi(text));
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@tiles") == 0) {
		nb_set_tiles(true);
		return settle() ? 0 : 1;
	}
	if (strncmp(tok, "@where", 6) == 0) {
		int px, py;
		if (find_player(&px, &py)) printf("player at %d,%d\n", px, py);
		return 0;
	}
	if (sscanf(tok, "@hold=%d,%d%c", &mx, &my, &tail) == 2) {
		nb_push_mouse(mx, my, 2, 0);
		return settle() ? 0 : 1;
	}
	if (strcmp(tok, "@save-async") == 0) {
		nb_request_save();
		return settle() ? 0 : 1;
	}
	if (strncmp(tok, "@expect=", 8) == 0) {
		if (expect(tok + 8)) return 0;
		fprintf(stderr, "expected text not on screen: %s\n", tok + 8);
		dump();
		return 1;
	}
	if (tok[0] == '^' && tok[1] && !tok[2]) {
		nb_push_key(KTRL(tok[1]), 0);
		return settle() ? 0 : 1;
	}
	for (const char *p = tok; *p; p++) {
		nb_push_key((unsigned char)*p, 0);
		if (!settle()) return 1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: %s <lib_dir> <data_dir> [token...]\n", argv[0]);
		return 2;
	}
	const nb_config cfg = {
		.lib_dir = argv[1], .data_dir = argv[2],
		.player_name = getenv("NARSIL_PLAYER") ? getenv("NARSIL_PLAYER") : "Harness",
		.cols = 80, .rows = 24, .log = log_stderr,
	};
	data_dir = argv[2];
	if (getenv("NARSIL_TILES")) nb_set_tiles(true);  /* as the apps do when tiles are on: before the game starts */
	if (!nb_start(&cfg)) { fprintf(stderr, "nb_start failed\n"); return 1; }
	if (!settle()) { dump(); return 1; }

	for (int i = 3; i < argc; i++) {
		if (nb_state() == NB_EXITED) break;
		if (run_token(argv[i]) != 0) return 1;
	}
	printf("state=%d exit=\"%s\" saves=%llu\n", (int)nb_state(),
		nb_state() == NB_EXITED ? nb_exit_message() : "",
		(unsigned long long)nb_save_count());
	return 0;
}
