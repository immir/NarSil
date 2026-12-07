/**
 * \file narsil_bridge.h
 * \brief Platform-neutral bridge between the NarSil core and a host UI.
 *
 * The game runs on its own thread and blocks inside TERM_XTRA_EVENT when it
 * needs input.  The host UI (Android, or the desktop test harness) never
 * blocks: it pushes keys, polls frames, and requests saves.
 *
 * Threading contract:
 *  - nb_start() is called once; everything else may be called from any
 *    thread after that.
 *  - Frames are double-buffered: the game thread draws into a private
 *    buffer and publishes it at TERM_XTRA_FRESH, so snapshots never tear.
 *  - Saves requested with nb_request_save() run on the game thread, and only
 *    at a safe point: while waiting for a top-level game command
 *    (cmd_get_hook(CTX_GAME)), when no command is half-executed.
 */
#ifndef NARSIL_BRIDGE_H
#define NARSIL_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The mobile apps' release; versionName (Android) and CFBundleShortVersionString (iOS) must match it. */
#define NB_APP_VERSION "0.5"

typedef struct {
	const char *lib_dir;     /* read-only data: gamedata/ customize/ help/ screens/ */
	const char *data_dir;    /* writable: user/ (save/ scores/ panic/ archive/) */
	const char *player_name; /* savefile name */
	int cols, rows;          /* main term size; at least 80x24 */
	void (*log)(const char *msg); /* optional; receives plog() output */
} nb_config;

enum nb_state { NB_IDLE = 0, NB_RUNNING = 1, NB_EXITED = 2 };

bool nb_start(const nb_config *cfg);

/*
 * The welcome screen offers the other game (NarSil / NarSil-Q).  Choosing it ends the game thread with this
 * exit message (nb_exit_message()); the app then starts again with the other game's lib and data dirs.
 */
#define NB_EXIT_SWITCH_GAME "switch-game"

/*
 * A native crash (SIGSEGV, SIGABRT, ...) leaves <data_dir>/crash.txt: the signal and call stack.  At the next
 * start, nb_crash_report copies its text into `out` (NUL-terminated, truncated to `cap`) and deletes the file;
 * false if there was none.  Call before nb_start.
 */
#define NB_CRASH_FILE "crash.txt"
bool nb_crash_report(const char *data_dir, char *out, size_t cap);
#ifdef NB_TEST_HOOKS
void nb_crash_for_test(void); /* raises SIGSEGV on the calling thread */
#endif

/* `code` is an Angband keycode (ui-event.h): Unicode, or ESCAPE/KC_ and ARROW_ codes. */
void nb_push_key(uint32_t code, uint8_t mods);

/*
 * A mouse press on term cell (x, y): button 1 = left (tap), 2 = right (long
 * press); mods are KC_MOD_* flags.  Out-of-range cells are dropped.
 */
void nb_push_mouse(int x, int y, int button, uint8_t mods);

/* Asynchronous; completes at the next safe point.  See nb_save_count(). */
void nb_request_save(void);
uint64_t nb_save_count(void);

/*
 * Copies the last published frame.  `cells` must hold 2 * cols * rows ints,
 * laid out as (codepoint, attr) pairs in row-major order; attr is the raw
 * Angband attr (colour index + MULT_BG * background mode).
 * Returns the frame generation; 0 means nothing has been published yet.
 */
uint64_t nb_snapshot(int32_t *cells, size_t n_ints, int *cursor_x,
		int *cursor_y, bool *cursor_visible);
uint64_t nb_generation(void);

int nb_cols(void);
int nb_rows(void);

/* Writes 0xRRGGBB for each of the first n Angband colours; returns count written. */
size_t nb_palette(uint32_t *rgb, size_t n);

/* ------------------------------------------------------------------------
 * Native map / status / commands (narsil_native.c)
 *
 * The map snapshot covers the whole level, one (codepoint, attr | flags << 16)
 * pair per grid in row-major order; glyphs and attrs are exactly what the
 * textui would draw.  meta[] is indexed by enum nb_meta.  Commands and
 * previews take effect only at the top-level command prompt
 * (meta[NB_META_AT_PROMPT]); requests made elsewhere are dropped.
 * ------------------------------------------------------------------------ */

enum nb_meta {
	NB_META_MAP_MODE,   /* the textui is showing the main map (no overlay screen) */
	NB_META_AT_PROMPT,  /* waiting for a top-level command */
	NB_META_WIDTH, NB_META_HEIGHT,
	NB_META_PLAYER_X, NB_META_PLAYER_Y,
	NB_META_HP, NB_META_MAX_HP,
	NB_META_VOICE, NB_META_MAX_VOICE,
	NB_META_DEPTH,      /* dungeon level; 50 ft each */
	NB_META_EXP,
	NB_META_CONTEXT,    /* enum nb_context flags */
	NB_META_FOE_X, NB_META_FOE_Y, /* tracked monster (attacked/targeted), -1 if none or unseen */
	NB_META_FOE_HEALTH, /* percent */
	NB_META_FOE_STANCE, /* enum nb_stance */
	NB_META_FOE_MORALE, /* as the sidebar shows it */
	NB_META_NEW_EXP,    /* experience available to spend */
	NB_META_TARGET_X, NB_META_TARGET_Y, /* the current target's grid, or -1 */
	NB_META_HP_WARN,    /* the hitpoint warning, in tenths of maximum health (0 = off) */
	NB_META_TILE_ALERT, NB_META_TILE_GLOW, /* the overlay tiles (row << 8 | column) for alert monsters / glowing objects, or -1 */
	NB_META_AUTO_MORE,  /* the game's "Automatically clear -more- prompts" option (see nb_set_auto_more()) */
	NB_META_THREATS,        /* monsters the look list would show: visible ones in view */
	NB_META_THREATS_ALERT,  /* of those, how many are awake to you (alert or more) */
	NB_META_THREAT_NEAREST, /* distance to the nearest of them, or -1 */
	NB_META_LIGHT_TURNS,    /* turns left on the wielded torch or lantern, or -1 if the light does not burn out (or none) */
	NB_META_MIN_DEPTH,      /* the shallowest level the player may now go up to (the depth clock); 50 ft each */
	NB_META_FEEL_SEQ,       /* counts the updates in which the player landed a blow, missed or killed: a change means feel the bits */
	NB_META_FEEL_BITS,      /* NB_FEEL_* of the latest such update */
	NB_META_RUN_SEQ,        /* counts the runs (and walks along a path) that have ended: a change means read the next two */
	NB_META_RUN_STEPS,      /* steps the latest run took */
	NB_META_RUN_STOP,       /* why it stopped: enum nb_run_stop, plus NB_RUN_PATH if it followed a path */
	NB_META_COUNT
};

/* Tracked monster's alertness / morale, as the textui sidebar shows it. */
enum nb_stance {
	NB_STANCE_NONE, NB_STANCE_SLEEPING, NB_STANCE_UNWARY, NB_STANCE_MINDLESS,
	NB_STANCE_FLEEING, NB_STANCE_CONFIDENT, NB_STANCE_AGGRESSIVE,
};

/* Name of the tracked monster ("" if none); changes with the map generation. */
size_t nb_foe_name(char *text, size_t cap);

/*
 * Quick slots: object kinds the player pinned to the action bar (the pack's
 * expanded item gives its kind as "#K \t kind" when it can be pinned).  The UI
 * keeps the list; the game publishes, with the map generation, one line per
 * kind "kind \t number carried \t short name", and uses one on request.
 */
enum { NB_QUICK_MAX = 4 };
void nb_set_quick_kinds(const int32_t *kinds, int n);
size_t nb_quick_slots(char *text, size_t cap);
void nb_request_use_kind(int kind);

/* What the player is standing on / next to, for context actions. */
enum nb_context {
	NB_CTX_UP_STAIRS       = 1 << 0,
	NB_CTX_DOWN_STAIRS     = 1 << 1,
	NB_CTX_FLOOR_ITEMS     = 1 << 2,
	NB_CTX_CAN_FIRE        = 1 << 3,  /* bow and ammunition in the first quiver */
	NB_CTX_CAN_THROW       = 1 << 4,  /* a throwing weapon to hand */
	NB_CTX_STEALTH         = 1 << 5,  /* stealth mode on */
	NB_CTX_SINGING         = 1 << 6,
	NB_CTX_ADJ_CLOSED_DOOR = 1 << 7,
	NB_CTX_ADJ_OPEN_DOOR   = 1 << 8,
	NB_CTX_ADJ_RUBBLE      = 1 << 9,
	NB_CTX_ADJ_TRAP        = 1 << 10, /* known, disarmable */
	NB_CTX_FORGE           = 1 << 11, /* standing on a forge */
	NB_CTX_DOWN_KNOWN      = 1 << 12, /* a known down staircase elsewhere on the level (NB_ACT_TRAVEL_DOWN) */
	NB_CTX_UP_KNOWN        = 1 << 13, /* likewise up */
	NB_CTX_CAN_FLETCH      = 1 << 15, /* has Fletchery and ordinary arrows (NB_ACT_FLETCH) */
	NB_CTX_FLOOR_SPECIAL   = 1 << 16, /* something underfoot is an artefact, an ego item, or has properties still to find (NB_CTX_FLOOR_ITEMS is also set) */
	NB_CTX_ADJ_CHEST       = 1 << 14, /* a closed chest underfoot or adjacent (NB_ACT_OPEN); a known-trapped one also sets NB_CTX_ADJ_TRAP */
	NB_CTX_BUILD_SAVABLE   = 1 << 18, /* turn 0: the character's build can still be saved (NB_CHARACTER_SAVE_BUILD) */
	NB_CTX_RESTING         = 1 << 19, /* resting (the map and status still update; a key or tap interrupts it) */
	NB_CTX_ADJ_SKELETON    = 1 << 17, /* an unsearched skeleton (NarSil-Q) underfoot or adjacent (NB_ACT_SEARCH) */
};

/* One-tap actions; each does what its key would at the command prompt. */
enum nb_action {
	NB_ACT_REST,          /* rest as needed */
	NB_ACT_HOLD,          /* pass a turn (stealth bonus) */
	NB_ACT_GO_DOWN, NB_ACT_GO_UP, NB_ACT_PICKUP,
	NB_ACT_STEALTH,       /* toggle stealth mode */
	NB_ACT_SONG,          /* change song */
	NB_ACT_FIRE_NEAREST, NB_ACT_THROW_NEAREST,
	NB_ACT_OPEN, NB_ACT_CLOSE, NB_ACT_DISARM, NB_ACT_TUNNEL, NB_ACT_BASH, NB_ACT_EXCHANGE,
	NB_ACT_INVENTORY, NB_ACT_EQUIPMENT, NB_ACT_MAP, NB_ACT_LOOK, NB_ACT_MESSAGES,
	NB_ACT_CHARACTER, NB_ACT_ABILITIES, NB_ACT_HELP,
	NB_ACT_SKILLS,        /* spend experience on skills */
	NB_ACT_CHARACTER_SCREEN, /* the textui character screen (rename, equipment flags, dump) */
	NB_ACT_SMITH,         /* smithing (at a forge to make things; elsewhere to browse) */
	NB_ACT_OPTIONS,       /* game options (NB_PROMPT_OPTIONS) */
	NB_ACT_KNOWLEDGE,     /* knowledge browser (NB_PROMPT_KNOWLEDGE) */
	NB_ACT_PANEL,         /* the character panel at its last tab */
	NB_ACT_REPEAT,        /* repeat the previous command (the game's 'n') */
	NB_ACT_TRAVEL_DOWN, NB_ACT_TRAVEL_UP, /* walk to the nearest known staircase */
	NB_ACT_FLETCH,        /* Fletchery: improve ordinary arrows */
	NB_ACT_FLOOR,         /* the pack, scrolled to what is on the floor */
	NB_ACT_EXPLORE,       /* walk on to the nearest unexplored grid or unseen item, again and again, until something calls for attention */
	NB_ACT_EXPLORE_STEP,  /* the same, one stop at a time */
	NB_ACT_SEARCH,        /* search the skeleton underfoot, else the adjacent one (NarSil-Q) */
	NB_ACT_FIRE_AIM,      /* fire, asking where: a direction, a grid or a monster (the aim prompt), even with none in view */
	NB_ACT_COUNT
};

/* Only at the command prompt, like travel. */
void nb_request_action(enum nb_action a);
/* NB_ACT_FIRE_NEAREST or NB_ACT_THROW_NEAREST at the visible monster on (x, y): it becomes the target first. */
void nb_request_action_at(enum nb_action a, int x, int y);

/*
 * Read-only descriptions, answered whenever the map is showing (even at
 * -more-).  nb_info() returns the latest; its generation moves per answer.
 *  inspect:   "Inspect" \t x \t y, then blocks headed "#M \t name \t state"
 *             (monster recall text follows), "#O \t name", "#F \t terrain"
 *  look list: "Look", then per interesting grid, nearest first: x \t y \t summary
 *  character: "Character"; "#S \t title" heads a section of rows label \t value \t attr \t detail;
 *             "#T \t text" is a paragraph.  Published by NB_ACT_CHARACTER.
 * Only what the player knows is described.
 */
void nb_request_inspect(int x, int y);
/* Rest (at the command prompt): a number of turns, or one of these (REST_* in player-util.h). */
enum { NB_REST_HP_AND_VOICE = -1, NB_REST_AS_NEEDED = -2, NB_REST_HP_OR_VOICE = -3 };
void nb_request_rest(int turns_or_mode);
/* Make the visible monster at (x, y) the target, then re-inspect that grid (Inspect header field 4 = is the target);
 * (-1, -1) clears the target. */
void nb_request_target(int x, int y);
void nb_request_look_list(void);
/* The same list, monsters only (the header line is "Monsters" instead of "Look"). */
void nb_request_look_monsters(void);

/* Sets the game's "Automatically clear -more- prompts" option (saved with the character); shown in NB_META_AUTO_MORE. */
void nb_set_auto_more(bool on);
uint64_t nb_info_generation(void);
size_t nb_info(char *text, size_t cap);

enum nb_cell_flag {
	NB_CELL_IN_VIEW = 1 << 0,
	NB_CELL_PLAYER  = 1 << 1,
	NB_CELL_MONSTER = 1 << 2,
	NB_CELL_OBJECT  = 1 << 3,
	NB_CELL_KNOWN   = 1 << 4,
	NB_CELL_ANIM    = 1 << 5,  /* the head of a bolt, missile or blast ring in flight: draw it prominently (the glyph and attr are the effect's) */
	NB_CELL_TRAIL   = 1 << 6,  /* where it just was, or the rest of a beam or blast: draw it fainter */
	NB_CELL_MARK    = 1 << 7,  /* a hit's damage digit */
};

uint64_t nb_map_generation(void);

/*
 * Map cells, NB_MAP_CELL_INTS ints each: glyph (Unicode), attr | NB_CELL_* << 16,
 * the MicroChasm tile ((row << 8) | column, 16x16 pixels in lib/tiles/microchasm/16x16.png) or -1
 * when tiles are off (nb_set_tiles), the terrain tile beneath it (tiles are transparent), and
 * NB_TILE_* bits: draw the alert / glow overlay tile (NB_META_TILE_*) on top.
 */
enum { NB_MAP_CELL_INTS = 5, NB_TILE_ALERT = 1, NB_TILE_GLOW = 2, NB_TILE_RAGE = 4 /* the player rages: draw the cell's tiles tinted red, as Sil-Q does */,
	NB_TILE_TORCH = 8192, /* in view and within the radius of the player's own light (apps flicker it) */
	NB_TILE_CHASM = 4096, /* the terrain is a chasm: apps may draw the void themselves, joining neighbouring cells */
	NB_TILE_SEEN = 2048, /* the player can see the cell now (else it is remembered); bits 8-10 hold its light level 0-7 */
	NB_TILE_LIGHT_SHIFT = 8,
	NB_TILE_SPARKLE = 128, /* the object is an artefact or ego item: apps may glint it */
	NB_TILE_FLOOR = 32, NB_TILE_WALL = 64, /* the cell's terrain is plain floor / solid wall: apps may vary the tile */
	NB_TILE_MON = 16, /* the cell holds a monster: apps may highlight it */
	NB_TILE_ITEM = 8 /* the cell's tile is an object on the floor: apps may draw it smaller than the terrain */ };

/* Draw the map with tiles as well (any thread); the next map snapshot has them. */
void nb_set_tiles(bool on);

/*
 * Extra lines in the pack's item description (default off): what an ego item gives in general, and what each
 * ability the item grants does.
 */
void nb_set_item_details(bool on);

/*
 * Fills meta[NB_META_COUNT] and, if `cells` holds NB_MAP_CELL_INTS * width * height ints,
 * the map.  Returns the generation, or 0 if cells was too small (call again
 * with a buffer sized from meta).
 */
uint64_t nb_map_snapshot(int32_t *meta, int32_t *cells, size_t n_ints);

/* Ghost path to (x, y), computed by the game's own pathfinder; see nb_path(). */
void nb_request_preview(int x, int y);
void nb_clear_preview(void);

/* Walk to an adjacent grid, pathfind to a far one, or pick up / hold on the player. */
void nb_request_travel(int x, int y);

/* Walk one step, or run, in keypad direction dir (1-9, not 5).  Only at the map prompt. */
void nb_request_move(int dir, bool run);

#ifdef NB_TEST_HOOKS
/* Host tests only: at the command prompt, take a fatal hit (as a monster's blow would). */
void nb_test_die(void);
void nb_test_game_seed(uint32_t seed); /* before the character is accepted: the game seed to use (0: random); the birth question is skipped */
void nb_test_message(int type); /* at the command prompt, send a game message of this MSG_ type (see the feel bits in the meta) */
void nb_test_anim(void); /* at the command prompt, play a bolt, a hit and a blast along the row east of the player */
int nb_test_anim_frames(void); /* how many published maps have had an animation laid over them */
void nb_test_depth(int level); /* at the command prompt, go straight to dungeon level `level` (50' each) */
/* Forges on the current level, and (NarSil-Q) the guaranteed forges made so far; only while the game waits for input. */
int nb_test_forges(int *fixed_made, int *depth);
void nb_test_chest(int kind); /* 11: a shortbow in hand and twenty arrows in the first quiver; 10: a plain sword with a property still to find on every open grid beside the player; 9: the player down to 1 hitpoint and no voice; 8: twenty plain arrows into the pack; 7: an awake, targeted orc soldier next to the player, its defence known; 6: the player rages; 5: an unsearched orc skeleton under the player (NarSil-Q); 0: a locked small chest under the player; 1: a trapped one; 2: a pile of four, reported as stepping on it would be; 3: a known short sword of Hador's House into the pack; 4: under the player, a known Hador's House sword and a plain one with a property still to find */
#endif

/* Path as (x, y) pairs: the target first, then each step; 0 = no path. */
uint64_t nb_path_generation(void);
size_t nb_path(int32_t *xy, size_t max_pairs);

/* ------------------------------------------------------------------------
 * Native prompts (narsil_prompt.c)
 *
 * When the game needs an answer it publishes a prompt and blocks until the UI
 * answers; nb_prompt_generation() moves on both open and close.
 * ------------------------------------------------------------------------ */

enum nb_prompt_kind {
	NB_PROMPT_NONE = 0,
	NB_PROMPT_ITEM = 1,    /* answer: item line index, -1 cancel */
	NB_PROMPT_CHECK = 3,   /* answer: 1 yes, 0 no */
	NB_PROMPT_AIM = 4,     /* answer: 1-9 direction, NB_AIM_*, or a grid; -1 cancel */
	NB_PROMPT_DIRECTION = 5, /* adjacent direction: answer 1-9 (5 only if allowed), -1 cancel */
	NB_PROMPT_CHOICE = 6,  /* pick one option: answer its index, -1 cancel */
	NB_PROMPT_SKILLS = 7,  /* spend experience: answer NB_SKILL_*, -1 cancel (undo) */
	NB_PROMPT_ABILITIES = 8, /* answer: an ability line index (learn, or switch on/off), -1 close */
	NB_PROMPT_SMITH = 9,   /* smithing: answer an option index, -1 back (see narsil_smith.c) */
	NB_PROMPT_TEXT = 10,   /* text entry: nb_answer_text(), NB_TEXT_RANDOM, or nb_answer(-1) to cancel */
	NB_PROMPT_SCREEN = 11, /* birth and death screens: answer an option index, NB_SCREEN_*, -1 back */
	NB_PROMPT_OPTIONS = 12, /* game options: answer a record's answer (see narsil_options.c), -1 back */
	NB_PROMPT_QUANTITY = 16, /* how many: title; maximum; default.  Answer 0..maximum, -1 cancel */
	NB_PROMPT_CHARACTER = 15, /* the panel's character tab (info format, see nb_info()): -1 close, NB_CHARACTER_SCREEN */
	NB_PROMPT_KNOWLEDGE = 14, /* knowledge browser (see narsil_knowledge.c): an entry index, NB_KNOW_COLLAPSE, -1 back */
	NB_PROMPT_PACK = 13,   /* every item, one expanded (see publish_pack()): NB_PACK_* answers, -1 close */
};

/* A buffer of NB_PROMPT_CAP always holds a whole prompt (plus its kind line). */
enum { NB_PROMPT_CAP = 64 * 1024 };

/* Ability line states (NB_PROMPT_ABILITIES). */
enum nb_ability_state {
	NB_ABILITY_LOCKED = 0,     /* missing skill points or a prerequisite */
	NB_ABILITY_AVAILABLE = 1,  /* can be learnt (if the experience is there) */
	NB_ABILITY_ON = 2, NB_ABILITY_OFF = 3,            /* learnt; switched on / off */
	NB_ABILITY_ITEM_ON = 4, NB_ABILITY_ITEM_OFF = 5,  /* granted by equipment */
};

/* Text prompt: title; default text; maximum length in bytes; 1 if NB_TEXT_RANDOM is offered. */
enum { NB_TEXT_RANDOM = 2 };
/* Screen answers besides an option index.  The birth stats screen answers like skills (NB_SKILL_*). */
/* Why the latest run stopped (NB_META_RUN_STOP); mirrors the engine's enum run_stop. */
enum nb_run_stop {
	NB_RUN_STOP_NONE = 0, NB_RUN_STOP_MONSTER = 1, NB_RUN_STOP_NOTICE = 2, NB_RUN_STOP_JUNCTION = 3,
	NB_RUN_STOP_ARRIVED = 4, NB_RUN_STOP_DISTURBED = 5, NB_RUN_PATH = 1 << 8
};

/* What happened since the previous update (NB_META_FEEL_BITS): for haptics. */
enum { NB_FEEL_HIT = 1, NB_FEEL_MISS = 2, NB_FEEL_KILL = 4,
	NB_FEEL_LEVEL = 8,   /* gained a level */
	NB_FEEL_ALARM = 16,  /* poisoned, paralysed, or something was summoned */
	NB_FEEL_DEATH = 32 };
enum { NB_SCREEN_RANDOM = 1000, NB_SCREEN_OPTIONS = 1001 };

enum { NB_KNOW_COLLAPSE = 99999, NB_KNOW_ACTION = 100000 };

/*
 * The character panel: while it is open (nb_panel_tab() >= 0), any prompt also
 * accepts NB_PANEL_TAB + tab to switch tabs, or NB_PANEL_CLOSE.
 */
enum nb_panel_tab {
	NB_TAB_PACK, NB_TAB_CHARACTER, NB_TAB_SKILLS, NB_TAB_ABILITIES, NB_TAB_KNOWLEDGE, NB_TAB_SMITH, NB_TAB_OPTIONS,
	NB_TAB_COUNT
};
enum { NB_PANEL_TAB = 1 << 24, NB_PANEL_CLOSE = NB_PANEL_TAB + NB_TAB_COUNT };
/* Character tab answers: the textui character screen (equipment flags), rename, write the character dump
 * to <data>/user/character-dump.txt (for the UI to share). */
enum { NB_CHARACTER_SCREEN = 1, NB_CHARACTER_RENAME = 2, NB_CHARACTER_DUMP = 3,
	NB_CHARACTER_SAVE_BUILD = 4 /* save the character's build (asks for a name); offered while NB_CTX_BUILD_SAVABLE */ };
/* The open panel tab, or -1 (any thread). */
int nb_panel_tab(void);

/* Pack answers: collapse; expand item i; action k of item i. */
enum { NB_PACK_COLLAPSE = 999, NB_PACK_EXPAND = 1000, NB_PACK_ACT = 100000, NB_PACK_ACT_STRIDE = 100 };

/* Skill answers: buy/sell a point in skill i, reset this session, or accept. */
enum { NB_SKILL_RESET = 1, NB_SKILL_ACCEPT = 2, NB_SKILL_BUY = 100, NB_SKILL_SELL = 200 };

/* Aim answers besides directions 1-9 (5 excluded). */
enum {
	NB_AIM_CURRENT = 100,       /* the existing target */
	NB_AIM_NEAREST = 101,       /* closest targetable monster */
	NB_AIM_GRID_BASE = 1 << 20, /* + y * NB_AIM_GRID_STRIDE + x: target that grid */
	NB_AIM_GRID_STRIDE = 1024,
};

enum nb_item_section {
	NB_ITEM_INVENTORY = 0, NB_ITEM_EQUIPMENT = 1, NB_ITEM_FLOOR = 2, NB_ITEM_THROWING = 3,
};

uint64_t nb_prompt_generation(void);

/*
 * The open prompt, if any, serialised as UTF-8 lines with tab-separated fields:
 *  ITEM:    prompt; then per item: section, label, glyph, attr, weight (1/10 lb), special (0 ordinary,
 *           1 known ego item, 2 known artefact,
 *           3 properties still unknown), name
 *  ACTIONS: item name; glyph, attr; per action: valid (0/1), label; "--"; description
 *  CHECK:   the question
 *  AIM:     "Aim"; range, current target x, y (-1 if none); per targetable
 *           monster, nearest first: x, y, in range (0/1), name
 *  CHOICE:  title; per option: label, description (may be empty)
 *  SKILLS:  "Skills", experience left; per skill: name, base, total, spent
 *           this session, cost of the next point
 *  DIRECTION: "Direction"; 5 allowed (0/1); per neighbour of interest:
 *           direction, x, y, what (door/open door/rubble/trap/monster)
 */
enum nb_prompt_kind nb_prompt(char *text, size_t cap);

/* Answer the open prompt; see enum nb_prompt_kind for each kind's values. */
void nb_answer(int32_t value);

/* Answer a text prompt (NB_PROMPT_TEXT: title line, then the default text). */
void nb_answer_text(const char *text);

/* Answer an item prompt with the index of an item line (0-based), or -1 to cancel. */
void nb_answer_item(int index);

/*
 * The message log (the newest few hundred), oldest first, one per line:
 * attr \t repeat count \t text.  The first mention of a special item's added name (its artefact or ego name)
 * is wrapped as NB_MARK_BEGIN, tier digit (1 ego, 2 artefact), name, NB_MARK_END.  The generation moves whenever a message is added.
 * A buffer of NB_MESSAGES_CAP always holds the whole log.
 */
#define NB_MARK_BEGIN '\x01'
#define NB_MARK_END '\x02'
/*
 * Coloured description text (monster recall, item descriptions, knowledge): a run in a colour other than white is
 * wrapped as NB_COLOUR_BEGIN, the colour (the game's attr index, as the character '@' + attr), text, NB_COLOUR_END.
 * Runs never span a newline.
 */
#define NB_COLOUR_BEGIN '\x03'
#define NB_COLOUR_END '\x04'
enum { NB_MESSAGES_CAP = 160 * 1024 };
uint64_t nb_messages_generation(void);
size_t nb_messages(char *text, size_t cap);

enum nb_state nb_state(void);
const char *nb_exit_message(void); /* valid once state is NB_EXITED */

/*
 * Test support: blocks until the game thread is waiting for input with an
 * empty key queue (or has exited).  Returns false on timeout.
 */
bool nb_wait_for_input(int timeout_ms);

#endif /* NARSIL_BRIDGE_H */
