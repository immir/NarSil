/**
 * \file narsil_internal.h
 * \brief Seams between the term bridge (narsil_bridge.c) and the native
 *        map/command layer (narsil_native.c).  Not part of the public API.
 */
#ifndef NARSIL_INTERNAL_H
#define NARSIL_INTERNAL_H

#include "narsil_bridge.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct textblock;

struct object;
struct smithing_cost;

/* Implemented by narsil_bridge.c: wake the game thread if it is waiting for input. */
void bridge_wake_game(void);
/* Game thread: do a requested save now if this is a safe point (the command prompt, or a screen it opened). */
void bridge_service_save(void);
/* Implemented by narsil_prompt.c (any thread): wake a native prompt's wait, to service a save. */
void native_prompt_wake(void);

/*
 * Implemented by narsil_bridge.c: report whether the game thread is blocked
 * waiting for the UI outside the term (a native prompt), for nb_wait_for_input().
 */
void bridge_set_idle(bool idle);

/* Implemented by narsil_prompt.c (game thread): install the native prompt hooks. */
void native_prompt_init(void);

/*
 * Implemented by narsil_prompt.c (game thread): the next direction prompt was
 * started by this native action; if exactly one neighbour fits it, answer
 * without asking.  Cleared by the prompt, or by the next command prompt.
 */
void native_prompt_set_intent(int nb_action);

/* Implemented by narsil_prompt.c (game thread, command prompt): spend experience on skills. */
void native_gain_skills(void);
/* Writes the character dump to user/character-dump.txt, the file the apps share; false if that failed. */
bool native_write_dump(void);
/* gain_skills() natively, in either context: 1 accepted, -1 cancelled. */
int native_skill_points(int cmd_context, bool reset);

/* Implemented by narsil_birth.c: birth_hook and death_hook (ui-game.h); game thread. */
void native_birth_init(void);
void native_options_normalise(void);
void native_do_birth(void);
void native_death_screen(void);
/* The splash screen (news.txt) and its pause, natively; true if the player chose the tutorial. */
/* The native welcome screen: what the player chose. */
enum welcome_choice { WELCOME_BEGIN, WELCOME_TUTORIAL, WELCOME_SWITCH_GAME };
enum welcome_choice native_welcome(void);
void native_abilities(void);

/* Implemented by narsil_native.c: the "extra item details" option (nb_set_item_details()). */
bool native_item_details_on(void);
/*
 * Implemented by narsil_combat.c (game thread, at a prompt): extra description lines for an item, newline-separated.
 * [obj] is MUTABLE only because the weapon numbers briefly swap it into the weapon slot to recompute the character's
 * state; the slot is restored before the function returns.
 */
size_t native_item_details(struct object *obj, char *buf, size_t cap);
/* Uses `obj` from the pack (quaff, eat, blow, use…; never Fire), as the pack's action would, inscription checks included. */
void native_use_object(struct object *obj);

/* Implemented by narsil_combat.c (game thread): choose the race the weapon numbers use (0: the last looked at or fought). */
/* The pack's foe picker as prompt records: "#F" (the choice, its name), then "#R" per foe (see narsil_combat.c). */

/* Implemented by narsil_prompt.c: 2 for a known artefact, 1 for a known ego item, 3 for one with properties still unknown ("??"), else 0; the name it adds to the item's description. */
int native_special_tier(const struct object *obj);
const char *native_special_name(const struct object *obj);

/* Implemented by narsil_prompt.c (game thread, command prompt): the pack.  True if a command was queued. */
bool native_pack(int focus_section);
/* At the next command prompt after a pack action: reopen the pack.  True if it queued another command. */
bool native_pack_resume(void);
void native_pack_restore_more(void);
void native_panel_reopen(int tab, int focus);
bool native_pack_pending(void);

/* Implemented by narsil_prompt.c (game thread): the character panel; true if a command was queued. */
bool native_panel(int tab_or_last, int pack_focus);
/* Implemented by narsil_birth.c: the name a character was last given, offered as the next one's default. */
void native_remember_name(const char *name);
/* A panel tab switch or close is unwinding the open screens. */
bool native_panel_leaving(void);
/* Implemented by narsil_native.c: the character sheet, info format. */
const char *native_character_text(void);
/* Implemented by narsil_smith.c: the panel's smithing tab; true if CMD_SMITH was queued to make the design. */
bool native_smith_tab(void);

/*
 * Implemented by narsil_tiles.c (game thread): the MicroChasm tile for a map
 * grid, (row << 8) | column in 16x16.png, or -1 (no tiles installed).
 */
struct grid_data;
struct native_tile_cell { int32_t fg, bg; bool alert, glow, rage, item, mon, floor, wall, sparkle, chasm, torch; };   /* each (row << 8) | column, or -1; rage: draw tinted; item: the tile is an object lying on the floor (apps may draw it smaller) */
bool native_tile(const struct grid_data *g, struct native_tile_cell *out);
/* The overlay tile for alert monsters (glow = false) or glowing objects, or -1. */
int32_t native_tile_overlay(bool glow);

/* Implemented by narsil_knowledge.c (game thread): the knowledge browser. */
void native_knowledge(void);
/* Just the history or the hall of fame (the death screen). */
void native_knowledge_history(void);
void native_knowledge_scores(void);

/* Implemented by narsil_options.c (game thread): the options screens. */
void native_options(void);
void native_options_birth(void);

/*
 * Implemented by narsil_prompt.c (game thread): build a prompt's text between
 * begin (takes the prompt lock, clears the text) and end, then ask (blocks for
 * the answer).  Text is truncated rather than overflowing.
 */
void native_prompt_begin(void);
void native_prompt_add(const char *fmt, ...);
/* The textblock as UTF-8 with tabs as spaces and its colours as NB_COLOUR_* runs; free with mem_free(). */
char *native_textblock_marked(struct textblock *tb);
void native_prompt_end(void);
int32_t native_ask(enum nb_prompt_kind kind);
/* Tabs and newlines to spaces, so a field stays one field. */
void native_sanitise(char *s);
/* The text of the last NB_PROMPT_TEXT answered with 1. */
void native_answer_text(char *buf, size_t cap);

/* Implemented by narsil_smith.c: smith_object_hook. */
struct object *native_smith_object(struct smithing_cost *cost);

/* Implemented by narsil_native.c; all game-thread only. */
void native_init(void);

/*
 * Publish map/status if changed.  `at_prompt`: the game is at the top-level
 * command prompt with no overlay screen, so native commands may run.
 */
void native_publish(bool at_prompt);
/* The message log changed behind the event handler's back (cleared for a new character): publish it again. */
void native_messages_changed(void);

/* Any request waiting for the game thread?  Any thread. */
bool native_has_request(void);

/*
 * Service requests while waiting for input.  Previews are answered in place.
 * Returns true if a command was stashed and the prompt must be woken (the
 * caller delivers a null keypress so textui_get_cmd returns).  Requests that
 * arrive away from the prompt are dropped: they were aimed at a stale screen.
 */
bool native_service(bool at_prompt);
void native_service_auto_more(bool at_prompt);

/* After textui_get_cmd returns: queue the stashed command, if any. */
void native_run_stashed(void);
void native_travel_report(void);
/* Between commands, while exploring: queue the next leg.  False if nothing was queued (not exploring, or it just ended). */
bool native_explore_step(void);
/* A key or a command from the player ends an exploration. */
void native_explore_cancel(void);
/* The terminal's delay for a spell or missile step was already spent showing it (see native_animate). */
bool native_absorb_delay(void);

/* Signal handler that records a crash in <data_dir>/NB_CRASH_FILE (narsil_crash.c). */
void bridge_install_crash_handler(const char *data_dir);

#endif /* NARSIL_INTERNAL_H */
