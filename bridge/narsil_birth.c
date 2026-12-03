/**
 * \file narsil_birth.c
 * \brief Native character creation (birth_hook) and death screen (death_hook).
 *
 * native_do_birth() is textui_do_birth() (ui-birth.c) stage for stage: the
 * same commands in the same order (CMD_BIRTH_INIT/RESET, CMD_CHOOSE_*, the
 * stat and skill point commands, CMD_NAME_CHOICE, CMD_HISTORY_CHOICE,
 * CMD_ACCEPT_CHARACTER), with each question published as an NB_PROMPT_SCREEN.
 *
 * Serialised screen (one record per line):
 *   Screen \t stage \t title
 *   #H \t text                         paragraphs above the options
 *   #O \t state \t label \t summary \t description    options, answered by index
 *   #S \t stat \t value \t spent \t next cost \t can sell \t can buy     (stage "stats")
 *   #P \t points left \t points in all                                 (stage "stats")
 *   #K \t skill \t total; #C \t combat line \t value                    (stage "stats")
 * Answers: an option index; -1 back; NB_SCREEN_* below; stats use NB_SKILL_*.
 */
#include "narsil_internal.h"

#include "angband.h"
#include "cmd-core.h"
#include "combat.h"
#include "gen-seed.h"
#include "game-event.h"
#include "game-input.h"
#include "init.h"
#include "message.h"
#include "obj-desc.h"
#include "obj-info.h"
#include "player.h"
#include "player-birth.h"
#include "player-abilities.h"
#include "player-calcs.h"
#include "player-skills.h"
#include "project.h"
#include "buildid.h"
#include "tutorial.h"
#include "wizard.h"
#include "ui-birth.h"
#include "ui-display.h"
#include "ui-game.h"
#include "ui-history.h"
#include "ui-options.h"
#include "ui-player.h"
#include "ui-prefs.h"
#include "ui-output.h"
#include "ui-score.h"
#include "z-textblock.h"

#include <assert.h>
#include <string.h>

enum birth_stage {
	BIRTH_BACK = -1, BIRTH_RESET = 0, BIRTH_QUICKSTART, BIRTH_RACE_CHOICE, BIRTH_HOUSE_CHOICE,
	BIRTH_SEX_CHOICE, BIRTH_STAT_POINTS, BIRTH_SKILL_POINTS, BIRTH_NAME_CHOICE, BIRTH_AHW_CHOICE,
	BIRTH_HISTORY_CHOICE, BIRTH_FINAL_CONFIRM, BIRTH_COMPLETE,
	BIRTH_BUILDS,	/* saved builds (this bridge's own stage; asked right after the reset) */
	BIRTH_OPTIONS	/* confirm the birth options that are on (this bridge's own stage; after sex) */
};

static const char *const skill_names_b[] = {
	#define SKILL(a, b) b,
	#include "list-skills.h"
	#undef SKILL
};
static const char *const stat_full[STAT_MAX] = { "Strength", "Dexterity", "Constitution", "Grace" };

/* Defined (without a header) in ui-birth.c. */
extern const char *list_player_flag_names[];

static bool quickstart_allowed;

static void on_enter_birth(game_event_type type, game_event_data *data, void *user)
{
	(void)type; (void)user;
	quickstart_allowed = data->flag;
}

/* ------------------------------------------------------------------------
 * Building screens
 * ------------------------------------------------------------------------ */

static void begin(const char *stage, const char *title)
{
	native_prompt_begin();
	native_prompt_add("Screen\t%s\t%s\n", stage, title);
}

static void para(const char *fmt, ...)
{
	char buf[1024];
	va_list vp;
	va_start(vp, fmt);
	vstrnfmt(buf, sizeof(buf), fmt, vp);
	va_end(vp);
	native_sanitise(buf);
	native_prompt_add("#H\t%s\n", buf);
}

static void option(int state, const char *label, const char *summary, const char *desc)
{
	char l[100], s[400], d[2000];
	my_strcpy(l, label, sizeof(l));
	my_strcpy(s, summary ? summary : "", sizeof(s));
	my_strcpy(d, desc ? desc : "", sizeof(d));
	native_sanitise(l); native_sanitise(s); native_sanitise(d);
	native_prompt_add("#O\t%d\t%s\t%s\t%s\n", state, l, s, d);
}

static int32_t ask_screen(void)
{
	native_prompt_end();
	return native_ask(NB_PROMPT_SCREEN);
}

/* race_help()/house_help(): stat adjustments, skill affinities and flags. */
static void traits(char *buf, size_t cap, const int stat_adj[STAT_MAX], const int skill_adj[SKILL_MAX],
		const bitflag *pflags, bool house)
{
	buf[0] = '\0';
	for (int j = 0; j < STAT_MAX; j++)
		my_strcat(buf, format("%s%s %+d", j ? " · " : "", stat_full[j], stat_adj[j]), cap);
	for (int j = 0; j < SKILL_MAX; j++) {
		const int adj = skill_adj[j];
		if (adj > 1 && house) my_strcat(buf, format(" · %s mastery", skill_names_b[j]), cap);
		else if (adj > 0) my_strcat(buf, format(" · %s affinity", skill_names_b[j]), cap);
		else if (adj < 0) my_strcat(buf, format(" · %s penalty", skill_names_b[j]), cap);
	}
	for (int j = 0; j < PF_MAX; j++)
		if (pf_has(pflags, j)) my_strcat(buf, format(" · %s", list_player_flag_names[j]), cap);
}

/* The character so far, as display_player(0) would show it. */
static void summary(void)
{
	para("%s, %s of the house of %s (%s)", player->full_name, player->race->name, player->house->short_name,
		player->sex->name);
	char line[400] = "";
	for (int i = 0; i < STAT_MAX; i++)
		my_strcat(line, format("%s%s %d", i ? " · " : "", stat_full[i], player->state.stat_use[i]), sizeof(line));
	para("%s", line);
	line[0] = '\0';
	for (int s = 0; s < SKILL_MAX; s++)
		my_strcat(line, format("%s%s %d", s ? " · " : "", skill_names_b[s], player->state.skill_use[s]), sizeof(line));
	para("%s", line);
	para("Health %d · Voice %d · Age %d · %d'%d\" · %d lb", player->mhp, player->msp, player->age,
		player->ht / 12, player->ht % 12, player->wt);
	if (player->history && player->history[0]) para("%s", player->history);
}

/* ------------------------------------------------------------------------
 * Stages
 * ------------------------------------------------------------------------ */

/* The experience a build starts with: it is made, and bought again, under the option it was saved with. */
static int build_budget(const struct player_build *b)
{
	return b->fixed_exp ? z_info->fixed_exp : z_info->start_exp;
}

/* "Delete a saved build": pick one to remove, or go back. */
static void delete_build_stage(void)
{
	for (;;) {
		struct player_build list[BUILD_MAX];
		const int n = builds_load(list, BUILD_MAX);
		if (n == 0) return;
		begin("builds-delete", "Delete a saved build");
		para("Which build do you want to delete?");
		for (int i = 0; i < n; i++) option(1, list[i].name, format("%s of %s", list[i].race, list[i].house), NULL);
		option(1, "Back", NULL, NULL);
		const int32_t a = ask_screen();
		if (a < 0 || a >= n) return;
		for (int i = a; i + 1 < n; i++) list[i] = list[i + 1];
		builds_save(list, n - 1);
	}
}

/*
 * Saved builds (see build_capture()): pick one and the character is made for
 * you up to its name; its abilities are bought when you accept it.
 */
static enum birth_stage builds_stage(void)
{
	/* A build switches the fixed-experience option to the one it was made with; coming back here (Back from a later screen) puts
	 * the player's own setting back, so choosing a build never changes the next character. */
	static bool build_set_option, own_fixed;
	if (build_set_option) { player->opts.opt[OPT_birth_fixed_exp] = own_fixed; build_set_option = false; }
	for (;;) {
		struct player_build list[BUILD_MAX];
		const int n = builds_load(list, BUILD_MAX);
		const enum birth_stage scratch = quickstart_allowed ? BIRTH_QUICKSTART : BIRTH_RACE_CHOICE;
		if (n == 0) return scratch;
		begin("builds", "New character");
		para("Choose everything yourself, or pick one of your saved builds to make the same character again: "
			"its race, house, stats, skills and abilities are bought for you, with the experience it was made with.");
		option(1, "Create a new character", "Choose the race, house, stats and skills yourself", NULL);
		for (int i = 0; i < n; i++) {
			const struct player_build *b = &list[i];
			const int cost = build_exp_cost(b);
			char names[1200] = "";
			for (int k = 0; k < b->n_abilities; k++) my_strcat(names, format("%s%s", k ? ", " : "", b->ability[k].name), sizeof(names));
			/* Always offered: one that costs more than you have is bought as far as it goes, and the next screen says so. */
			option(cost >= 0, b->name,
				format("Saved build · %s of %s · %d abilit%s · %d experience%s", b->race, b->house, b->n_abilities,
					b->n_abilities == 1 ? "y" : "ies", cost,
					cost > build_budget(b) ? format(" (it starts with %d: bought as far as it goes)", build_budget(b)) : ""),
				names[0] ? names : "No abilities.");
		}
		option(1, "Delete a saved build", NULL, NULL);
		const int32_t a = ask_screen();
		if (a == NB_SCREEN_OPTIONS) { native_options_birth(); continue; }
		if (a == 0) { build_clear_pending(); return scratch; }
		if (a >= 1 && a <= n) {
			const struct player_build *b = &list[a - 1];
			build_clear_pending();
			own_fixed = OPT(player, birth_fixed_exp);
			build_set_option = true;
			build_run_birth(b);
			if (build_shortfall(b) > 0) {
				begin("builds-note", "Not the whole build");
				para("This character could not afford every point of the build, so some stat or skill points were not bought. "
					"You can fix them on the next screens.");
				option(1, "Continue", NULL, NULL);
				(void)ask_screen();
			}
			return BIRTH_NAME_CHOICE;
		}
		if (a == n + 1) delete_build_stage();
	}
}

static enum birth_stage quickstart_stage(void)
{
	for (;;) {
		begin("quickstart", "New character");
		para("A new character based on your previous one:");
		summary();
		option(1, "Use this character", NULL, NULL);
		option(arg_force_name ? 0 : 1, "Change name and history", NULL, NULL);
		option(1, "Create a new character", NULL, NULL);
		const int32_t a = ask_screen();
		if (a == NB_SCREEN_OPTIONS) { native_options_birth(); continue; }
		if (a == 0) { cmdq_push(CMD_ACCEPT_CHARACTER); return BIRTH_COMPLETE; }
		if (a == 1 && !arg_force_name) return BIRTH_NAME_CHOICE;
		if (a == 2) {
			cmdq_push(CMD_BIRTH_RESET);
			cmdq_push(CMD_RESET_STATS);
			return BIRTH_RACE_CHOICE;
		}
	}
}

/* menu_question() for race, house and sex. */
static enum birth_stage choice_stage(enum birth_stage current)
{
	const char *stage, *title, *hint;
	cmd_code command;
	int n = 0;
	if (current == BIRTH_RACE_CHOICE) {
		stage = "race"; title = "Race"; hint = "Race affects stats, skills, and other character traits.";
		command = CMD_CHOOSE_RACE;
		for (struct player_race *r = races; r; r = r->next) n++;
	} else if (current == BIRTH_HOUSE_CHOICE) {
		stage = "house"; title = "House"; hint = "House affects stats, skills, and other character traits.";
		command = CMD_CHOOSE_HOUSE;
		while (player_house_from_count(n)) n++;
	} else {
		stage = "sex"; title = "Sex"; hint = "Sex has no gameplay effect.";
		command = CMD_CHOOSE_SEX;
		for (struct player_sex *s = sexes; s; s = s->next) n++;
	}
	for (;;) {
		begin(stage, title);
		para("%s", hint);
		for (int i = 0; i < n; i++) {
			char t[400];
			if (current == BIRTH_RACE_CHOICE) {
				const struct player_race *r = player_id2race(i);
				traits(t, sizeof(t), r->stat_adj, r->skill_adj, r->pflags, false);
				option(1, r->name, t, r->desc);
			} else if (current == BIRTH_HOUSE_CHOICE) {
				const struct player_race *r = player->race;
				const struct player_house *h = player_house_from_count(i);
				int stats[STAT_MAX], skills[SKILL_MAX];
				for (int j = 0; j < STAT_MAX; j++) stats[j] = r->stat_adj[j] + h->stat_adj[j];
				for (int j = 0; j < SKILL_MAX; j++) skills[j] = r->skill_adj[j] + h->skill_adj[j];
				traits(t, sizeof(t), stats, skills, r->pflags, true);
				option(1, h->name, t, h->desc);
			} else {
				option(1, player_id2sex(i)->name, NULL, NULL);
			}
		}
		const int32_t a = ask_screen();
		if (a == NB_SCREEN_OPTIONS) { native_options_birth(); continue; }
		if (a < 0) return BIRTH_BACK;
		const int pick = a == NB_SCREEN_RANDOM ? randint0(n) : a;
		if (pick < 0 || pick >= n) continue;
		cmdq_push(command);
		cmd_set_arg_choice(cmdq_peek(), "choice", pick);
		return current + 1;
	}
}

static int birth_options_on(void)
{
	int n = 0;
	for (int i = 0; i < OPT_MAX; i++)
		if (option_type(i) == OP_BIRTH && player->opts.opt[i]) n++;
	return n;
}

/* After sex, before any experience is spent: the birth options that are on, to keep or change. */
static void seed_stage(void);

static enum birth_stage options_stage(const bool backwards)
{
	for (;;) {
		if (!birth_options_on()) { if (!backwards) seed_stage(); return backwards ? BIRTH_SEX_CHOICE : BIRTH_STAT_POINTS; }
		begin("birth-options", "Birth options");
		para("These birth options are on for this character. They change how the game is played, and cannot be changed once it begins.");
		for (int i = 0; i < OPT_MAX; i++)
			if (option_type(i) == OP_BIRTH && player->opts.opt[i]) para("%s", option_desc(i));
		option(1, "Keep them and continue", NULL, NULL);
		option(1, "Change birth options", NULL, NULL);
		const int32_t a = ask_screen();
		if (a == NB_SCREEN_OPTIONS || a == 1) {
			native_options_birth();
			birth_sync_exp(player);
			continue;
		}
		if (a < 0) return BIRTH_SEX_CHOICE;
		seed_stage();
		return BIRTH_STAT_POINTS;
	}
}

static struct { int spent[STAT_MAX], inc[STAT_MAX], left; } stat_pts;

static void on_stat_points(game_event_type type, game_event_data *data, void *user)
{
	(void)type; (void)user;
	memcpy(stat_pts.spent, data->points.points, sizeof(stat_pts.spent));
	memcpy(stat_pts.inc, data->points.inc_points, sizeof(stat_pts.inc));
	stat_pts.left = data->points.remaining;
}

/* What the stats feed: each skill, then the combat lines (only those that apply yet). */
static void stat_figures(void)
{
	const struct player_state *const st = &player->state;
	for (int s = 0; s < SKILL_MAX; s++)
		native_prompt_add("#K\t%s\t%d\n", skill_names_b[s], st->skill_use[s]);
	/* No kit yet at birth: show dice and protection only once there is some. */
	const int pmin = protection_roll(player, PROJ_HURT, true, MINIMISE), pmax = protection_roll(player, PROJ_HURT, true, MAXIMISE);
	native_prompt_add("#C\tAttack\t%s\n", st->mds > 1 ? format("(%+d, %dd%d)", st->skill_use[SKILL_MELEE], st->mdd, st->mds)
		: format("%+d", st->skill_use[SKILL_MELEE]));
	if (st->ads > 1) native_prompt_add("#C\tBows\t(%+d, %dd%d)\n", st->skill_use[SKILL_ARCHERY], st->add, st->ads);
	native_prompt_add("#C\tDefence\t%s\n", pmax > 0 ? format("[%+d, %d-%d]", st->skill_use[SKILL_EVASION], pmin, pmax)
		: format("%+d", st->skill_use[SKILL_EVASION]));
	native_prompt_add("#C\tHealth\t%d\n", player->mhp);
	native_prompt_add("#C\tVoice\t%d\n", player->msp);
}

/* stat_points_start/command/stop: one native screen per change. */
static enum birth_stage stats_stage(void)
{
	event_add_handler(EVENT_STATPOINTS, on_stat_points, NULL);
	enum birth_stage next = BIRTH_STAT_POINTS;
	while (next == BIRTH_STAT_POINTS) {
		cmdq_push(CMD_REFRESH_STATS);
		cmdq_execute(CTX_BIRTH);
		int total = stat_pts.left;
		for (int i = 0; i < STAT_MAX; i++) total += stat_pts.spent[i];
		begin("stats", "Stats");
		para("Spend points on your stats; the rest of your experience goes on skills next.");
		for (int i = 0; i < STAT_MAX; i++)
			native_prompt_add("#S\t%s\t%d\t%d\t%d\t%d\t%d\n", stat_full[i], player->state.stat_use[i], stat_pts.spent[i],
				stat_pts.inc[i], stat_pts.spent[i] > 0, stat_pts.inc[i] <= stat_pts.left);
		native_prompt_add("#P\t%d\t%d\n", stat_pts.left, total);
		stat_figures();
		const int32_t a = ask_screen();
		if (a >= NB_SKILL_BUY && a < NB_SKILL_BUY + STAT_MAX) {
			cmdq_push(CMD_BUY_STAT);
			cmd_set_arg_choice(cmdq_peek(), "choice", a - NB_SKILL_BUY);
		} else if (a >= NB_SKILL_SELL && a < NB_SKILL_SELL + STAT_MAX) {
			cmdq_push(CMD_SELL_STAT);
			cmd_set_arg_choice(cmdq_peek(), "choice", a - NB_SKILL_SELL);
		} else if (a == NB_SKILL_RESET) {
			cmdq_push(CMD_RESET_STATS);
			cmd_set_arg_choice(cmdq_peek(), "choice", false);
		} else if (a == NB_SKILL_ACCEPT) {
			next = BIRTH_SKILL_POINTS;
		} else if (a < 0) {
			next = BIRTH_BACK;
		}
		cmdq_execute(CTX_BIRTH);
	}
	event_remove_handler(EVENT_STATPOINTS, on_stat_points, NULL);
	return next;
}

/* NB_PROMPT_TEXT: true and buf set if answered. */
static bool ask_text(const char *title, char *buf, size_t cap, bool random_allowed)
{
	for (;;) {
		native_prompt_begin();
		native_prompt_add("%s\n%s\n%d\n%d\n", title, buf, (int)cap - 1, random_allowed);
		native_prompt_end();
		const int32_t a = native_ask(NB_PROMPT_TEXT);
		if (a == 1) { native_answer_text(buf, cap); return true; }
		if (a == NB_TEXT_RANDOM && random_allowed) { player_random_name(buf, cap); continue; }
		return false;
	}
}

/*
 * get_seed_command(): the dungeon's seed, a number (blank: a random one); only if the birth option is on, and not if one
 * was already given.  The prompt is a text prompt with a seed page after its four lines:
 *   #S \t summary shown (0/1) \t deepest level \t visits per level \t best finds only (0/1)
 *   #T \t a line of the seed's summary (what it holds on each level, from the seed catalog)
 * The app answers with the seed's text, or, to act on the page, "\t" + action + "\t" + seed + "\t" + shown + "\t" +
 * depth + "\t" + visits + "\t" + best finds only (optional), where action is R (a random seed) or U (update the summary); anything else is the seed.
 */
enum { SEED_SUMMARY_DEPTH = 6, SEED_SUMMARY_VISITS = 2, SEED_SUMMARY_MAX_DEPTH = 12, SEED_SUMMARY_MAX_VISITS = 5, SEED_SUMMARY_CAP = 40000 };

/* Asked once for each character: reset when birth starts over */
static bool seed_asked;

static void seed_stage(void)
{
	char text[8] = "";
	bool show = false, best = true;
	int depth = SEED_SUMMARY_DEPTH, visits = SEED_SUMMARY_VISITS;
	char *summary = NULL;

	if (seed_asked || seed_game_requested || !OPT(player, birth_choose_seed)) return;
	seed_asked = true;
	for (;;) {
		native_prompt_begin();
		native_prompt_add("Dungeon seed (up to six hex digits; blank for a random one)\n%s\n%d\n1\n#S\t%d\t%d\t%d\t%d\n", text, 6, show, depth, visits, best);
		if (show && summary) {
			const char *line = summary;

			for (int used = 0; *line && used < SEED_SUMMARY_CAP;) {
				const char *const end = strchr(line, '\n');
				const int n = end ? (int)(end - line) : (int)strlen(line);

				native_prompt_add("#T\t%.*s\n", n, line);
				used += n + 4;
				line += n + (end ? 1 : 0);
			}
		}
		native_prompt_end();
		if (native_ask(NB_PROMPT_TEXT) != 1) break;

		char answer[256];
		uint32_t seed = 0;

		native_answer_text(answer, sizeof(answer));
		if (answer[0] != '\t') {
			if (seed_parse(answer, &seed_game_requested)) break;
			seed_game_requested = 0;
			text[0] = '\0';
			msg("A seed is up to six hex digits, 1 to FFFFFF.");
			continue;
		}
		/* "\tA\tseed\tshown\tdepth\tvisits" */
		char action = answer[1];
		char *field = answer + 3;
		int n = 0;

		for (char *f = field; f && n < 5; n++) {
			char *const tab = strchr(f, '\t');
			if (tab) *tab = '\0';
			if (n == 0) my_strcpy(text, f, sizeof(text));
			if (n == 1) show = f[0] == '1';
			if (n == 2) depth = atoi(f);
			if (n == 3) visits = atoi(f);
			if (n == 4) best = f[0] != '0';
			f = tab ? tab + 1 : NULL;
		}
		depth = MAX(1, MIN(depth, SEED_SUMMARY_MAX_DEPTH));
		visits = MAX(1, MIN(visits, SEED_SUMMARY_MAX_VISITS));
		if (action == 'R') seed_text(text, sizeof(text), seed_random());
		string_free(summary);
		summary = NULL;
		if (!show) continue;
		if (seed_parse(text, &seed) && seed) summary = seed_summary(seed, depth, visits, best);
		else summary = string_make("Give a seed (a number), or press Random, to see what it holds.");
	}
	string_free(summary);
}

static void last_name_path(char *path, size_t cap)
{
	path_build(path, cap, ANGBAND_DIR_USER, "last-name.txt");
}

/* The name last given to a character, if there is one: `name` is left alone otherwise. */
static void last_name(char *name, size_t cap)
{
	char path[1024], line[PLAYER_NAME_LEN];
	last_name_path(path, sizeof(path));
	ang_file *const fp = file_open(path, MODE_READ, FTYPE_TEXT);
	if (!fp) return;
	if (file_getl(fp, line, sizeof(line)) && line[0]) my_strcpy(name, line, cap);
	file_close(fp);
}

void native_remember_name(const char *name)
{
	char path[1024];
	if (!name[0]) return;
	last_name_path(path, sizeof(path));
	ang_file *const fp = file_open(path, MODE_WRITE, FTYPE_TEXT);
	if (!fp) return;
	file_putf(fp, "%s\n", name);
	file_close(fp);
}

/* get_name_command(). */
static enum birth_stage name_stage(void)
{
	if (arg_name[0]) my_strcpy(player->full_name, arg_name, sizeof(player->full_name));
	if (arg_force_name) { seed_stage(); return BIRTH_HISTORY_CHOICE; }
	char name[PLAYER_NAME_LEN], initial[PLAYER_NAME_LEN];
	my_strcpy(initial, player->full_name, sizeof(initial));
	last_name(initial, sizeof(initial));
	my_strcpy(name, initial, sizeof(name));
	if (!ask_text("Your character's name", name, sizeof(name), true)) return BIRTH_BACK;
	if (!name[0]) my_strcpy(name, initial, sizeof(name));
	if (!savefile[0] && savefile_name_already_used(name, true, true)
			&& !get_check("A savefile for that name exists.  Overwrite it? "))
		return BIRTH_BACK;
	native_remember_name(name);
	cmdq_push(CMD_NAME_CHOICE);
	cmd_set_arg_string(cmdq_peek(), "name", name);
	seed_stage();
	return BIRTH_HISTORY_CHOICE;
}

/* get_ahw_command(). */
static enum birth_stage ahw_stage(void)
{
	for (;;) {
		begin("ahw", "Age, height and weight");
		para("Age %d · height %d'%d\" · weight %d lb", player->age, player->ht / 12, player->ht % 12, player->wt);
		option(1, "Accept", NULL, NULL);
		option(1, "Roll again", NULL, NULL);
		const int32_t a = ask_screen();
		if (a < 0) return BIRTH_BACK;
		if (a == 0) return BIRTH_HISTORY_CHOICE;
		if (a == 1) get_ahw(player);
	}
}

/* get_history_command(). */
static enum birth_stage history_stage(void)
{
	begin("history", "History");
	para("%s", player->history ? player->history : "");
	option(1, "Accept", NULL, NULL);
	option(1, "Edit", NULL, NULL);
	const int32_t a = ask_screen();
	if (a < 0) return BIRTH_BACK;
	if (a == 0) return BIRTH_FINAL_CONFIRM;
	char history[240];
	my_strcpy(history, player->history ? player->history : "", sizeof(history));
	if (!ask_text("Your character's history", history, sizeof(history), false)) return BIRTH_BACK;
	cmdq_push(CMD_HISTORY_CHOICE);
	cmd_set_arg_string(cmdq_peek(), "history", history);
	return BIRTH_HISTORY_CHOICE;
}

/* get_confirm_command(). */
static enum birth_stage confirm_stage(void)
{
	begin("confirm", "Ready?");
	summary();
	option(1, "Begin the adventure", NULL, NULL);
	option(1, "Start over", NULL, NULL);
	const int32_t a = ask_screen();
	if (a < 0) return BIRTH_BACK;
	if (a == 1) return BIRTH_RESET;
	cmdq_push(CMD_ACCEPT_CHARACTER);
	return BIRTH_COMPLETE;
}

/* textui_do_birth(), stage for stage. */
void native_do_birth(void)
{
	enum birth_stage current = BIRTH_RESET, prev = BIRTH_BACK, next = current;
	bool done = false;
	messages_clear();
	native_messages_changed();
	cmdq_push(CMD_BIRTH_INIT);
	cmdq_execute(CTX_BIRTH);
	while (!done) {
		switch (current) {
			case BIRTH_RESET:
				seed_asked = false;
				cmdq_push(CMD_BIRTH_RESET);
				next = BIRTH_BUILDS;
				break;
			case BIRTH_BUILDS:
				next = builds_stage();
				break;
			case BIRTH_QUICKSTART:
				next = quickstart_stage();
				done = next == BIRTH_COMPLETE;
				break;
			case BIRTH_RACE_CHOICE:
			case BIRTH_HOUSE_CHOICE:
			case BIRTH_SEX_CHOICE:
				next = choice_stage(current);
				if (next == BIRTH_BACK) next = current - 1;
				if (next == BIRTH_QUICKSTART) next = BIRTH_RESET;
				if (current == BIRTH_SEX_CHOICE && next == BIRTH_STAT_POINTS) next = BIRTH_OPTIONS;
				break;
			case BIRTH_OPTIONS:
				next = options_stage(false);
				break;
			case BIRTH_STAT_POINTS:
				next = stats_stage();
				if (next == BIRTH_BACK) next = options_stage(true);
				break;
			case BIRTH_SKILL_POINTS: {
				const int action = native_skill_points(CTX_BIRTH, prev == BIRTH_STAT_POINTS);
				next = action > 0 ? BIRTH_NAME_CHOICE : action < 0 ? BIRTH_STAT_POINTS : BIRTH_SKILL_POINTS;
				break;
			}
			case BIRTH_NAME_CHOICE:
				next = name_stage();
				if (next == BIRTH_BACK) next = BIRTH_SKILL_POINTS;
				break;
			case BIRTH_AHW_CHOICE:
				next = ahw_stage();
				if (next == BIRTH_BACK) next = BIRTH_NAME_CHOICE;
				break;
			case BIRTH_HISTORY_CHOICE:
				next = history_stage();
				if (next == BIRTH_BACK) next = BIRTH_AHW_CHOICE;
				break;
			case BIRTH_FINAL_CONFIRM:
				next = confirm_stage();
				if (next == BIRTH_BACK) next = BIRTH_HISTORY_CHOICE;
				done = next == BIRTH_COMPLETE;
				break;
			default:
				break;
		}
		prev = current;
		current = next;
		cmdq_execute(CTX_BIRTH);
	}
}

/* ------------------------------------------------------------------------
 * Welcome (the splash screen, news.txt, and its "press any key")
 * ------------------------------------------------------------------------ */

/* Drops {colour}...{/} markup; true if the line had any (the verse is the coloured part). */
static bool strip_markup(char *s)
{
	bool marked = false;
	char *out = s;
	for (const char *in = s; *in; ) {
		if (*in == '{') {
			const char *const close = strchr(in, '}');
			if (close) { marked = true; in = close + 1; continue; }
		}
		*out++ = *in++;
	}
	*out = '\0';
	return marked;
}

/* A character who has died leaves its savefile behind (the next birth starts from it), so a marker says the splash screen
 * should offer a new game rather than Continue; it goes once a living character is loaded or born. */
static void dead_marker_path(char *path, size_t len)
{
	path_build(path, len, ANGBAND_DIR_USER, "dead");
}

static void dead_marker_set(void)
{
	char path[1024];
	dead_marker_path(path, sizeof(path));
	ang_file *const f = file_open(path, MODE_WRITE, FTYPE_TEXT);
	if (f) file_close(f);
}

static void dead_marker_clear(game_event_type type, game_event_data *data, void *user)
{
	char path[1024];
	(void)type; (void)data; (void)user;
	dead_marker_path(path, sizeof(path));
	if (file_exists(path)) file_delete(path);
}

enum welcome_choice native_welcome(void)
{
	char path[1024], line[1024], prose[2048] = "";
	begin("welcome", game_title());
	path_build(path, sizeof(path), ANGBAND_DIR_SCREENS, "news.txt");
	ang_file *const fp = file_open(path, MODE_READ, FTYPE_TEXT);
	while (fp && file_getl(fp, line, sizeof(line))) {
		const bool verse = strip_markup(line);
		const char *text = line;
		while (*text == ' ') text++;
		if (verse) { if (*text) native_prompt_add("#V\t%s\n", text); continue; }
		if (!*text) { if (prose[0]) para("%s", prose); prose[0] = '\0'; continue; }
		my_strcat(prose, prose[0] ? " " : "", sizeof(prose));
		my_strcat(prose, text, sizeof(prose));
	}
	if (prose[0]) para("%s", prose);
	if (fp) file_close(fp);
	para("Version %s (engine %s)", NB_APP_VERSION, buildver);
	/* A character to carry on with, or the start of a new one */
	char dead[1024];
	dead_marker_path(dead, sizeof(dead));
	option(1, file_exists(savefile) && !file_exists(dead) ? "Continue" : "New game", NULL, NULL);
	option(1, "Tutorial", "A short guided dungeon; your own character is untouched.", NULL);
	if (z_info->game_silq)
		option(1, "Play NarSil instead", "NarSil itself; each game keeps its own characters and saves.", NULL);
	else
		option(1, "Play NarSil-Q instead", "NarSil's engine playing Sil-Q 1.5.1: its monsters, items, "
			"abilities, songs and rules; each game keeps its own characters and saves.", NULL);
	switch (ask_screen()) {
		case 1: return WELCOME_TUTORIAL;
		case 2: return WELCOME_SWITCH_GAME;
		default: return WELCOME_BEGIN;
	}
}

/* ------------------------------------------------------------------------
 * Tutorial notes (tutorial_textblock_show_hook): a card over the map
 * ------------------------------------------------------------------------ */

static void native_tutorial_note(textblock *tb, const char *header)
{
	char title[120];
	my_strcpy(title, header ? header : "Note", sizeof(title));
	begin("note", title);
	char line[1024];
	size_t n = 0;
	for (const wchar_t *w = textblock_text(tb); ; w++) {
		if (!*w || *w == L'\n') {
			line[n] = '\0';
			if (n) para("%s", line);
			n = 0;
			if (!*w) break;
			continue;
		}
		char mb[8];
		const int k = text_wctomb(mb, *w);
		if (k > 0 && n + (size_t)k < sizeof(line)) { memcpy(line + n, mb, (size_t)k); n += (size_t)k; }
	}
	option(1, "Continue", NULL, NULL);
	(void)ask_screen();
}

/* ------------------------------------------------------------------------
 * Poems (EVENT_POEM): the verse on entering the dungeon, the throne room, victory
 * ------------------------------------------------------------------------ */

static const char *poem_title(const char *filename)
{
	if (strstr(filename, "entry_poetry")) return "The Gates of Angband";
	if (streq(filename, "throne_poetry")) return "The Throne of Morgoth";
	if (streq(filename, "ultimate_bug")) return "Victory";
	return "Verse";
}

/* Each line a verse line, its leading spaces (the poem's indentation) kept. */
static void native_poem(const char *filename, textblock *text)
{
	if (!filename) {
		assert(text);
		native_tutorial_note(text, NULL);
		return;
	}
	char path[1024], line[1024];
	path_build(path, sizeof(path), ANGBAND_DIR_GAMEDATA, format("%s.txt", filename));
	ang_file *const fp = file_open(path, MODE_READ, FTYPE_TEXT);
	if (!fp) return;
	begin("poem", poem_title(filename));
	while (file_getl(fp, line, sizeof(line))) {
		native_sanitise(line);
		native_prompt_add("#V\t%s\n", line);
	}
	file_close(fp);
	option(1, "Continue", NULL, NULL);
	(void)ask_screen();
}

/* ------------------------------------------------------------------------
 * Death (death_screen() in ui-death.c)
 * ------------------------------------------------------------------------ */

enum { DEATH_SHEET, DEATH_GEAR, DEATH_MESSAGES, DEATH_HISTORY, DEATH_SCORES, DEATH_NEW_GAME, DEATH_QUIT };

static void death_messages_screen(void)
{
	begin("text", "Final messages");
	const int n = MIN((int)messages_num(), 60);
	for (int age = n - 1; age >= 0; age--) para("%s", message_str((uint16_t)age));
	(void)ask_screen();
}

static void death_sheet_screen(void)
{
	begin("text", "Character");
	summary();
	para("Experience %d · deepest %d ft · %d turns", player->exp, player->max_depth * 50, player->turn);
	(void)ask_screen();
}

/* death_examine(): pick items to read about until cancelled. */
static void death_gear_screen(void)
{
	struct object *obj;
	while (get_item(&obj, "Examine which item? ", "You have nothing to examine.", 0, NULL,
			USE_INVEN | USE_QUIVER | USE_EQUIP | IS_HARMLESS)) {
		char header[120];
		object_desc(header, sizeof(header), obj, ODESC_PREFIX | ODESC_FULL | ODESC_CAPITAL, player);
		textblock *tb = object_info(obj, OINFO_NONE);
		begin("text", header);
		char line[1024];
		size_t n = 0;
		for (const wchar_t *w = textblock_text(tb); ; w++) {
			if (!*w || *w == L'\n') {
				line[n] = '\0';
				if (n) para("%s", line);
				n = 0;
				if (!*w) break;
				continue;
			}
			char mb[8];
			const int k = text_wctomb(mb, *w);
			if (k > 0 && n + (size_t)k < sizeof(line)) { memcpy(line + n, mb, (size_t)k); n += (size_t)k; }
		}
		textblock_free(tb);
		(void)ask_screen();
	}
}

void native_death_screen(void)
{
	event_signal(EVENT_INPUT_FLUSH);
	event_signal(EVENT_MESSAGE_FLUSH);
	const char *fate = player->escaped ? "You have escaped" : streq(player->died_from, "Retiring") ? "You have retired"
		: "You have been slain";
	/* Written now, while the death is the last thing in the message log: the death screen's Share dump sends it. */
	const bool dumped = native_write_dump();
	dead_marker_set();
	while (!play_again) {
		begin("death", fate);
		if (!player->escaped && !streq(player->died_from, "Retiring"))
			para("%s was killed by %s at %d ft.", player->full_name, player->died_from, player->depth * 50);
		para("Experience %d · deepest %d ft · %d turns", player->exp, player->max_depth * 50, player->turn);
		{ char seed[8]; seed_text(seed, sizeof(seed), seed_game); para("Seed %s", seed); }
		if (!dumped) para("The character dump could not be written.");
		option(1, "Character", NULL, NULL);
		option(1, "Inventory and equipment", NULL, NULL);
		option(1, "Final messages", NULL, NULL);
		option(1, "Character history", NULL, NULL);
		option(1, "Scores", NULL, NULL);
		option(1, "New character", NULL, NULL);
		option(1, "Quit", NULL, NULL);
		switch (ask_screen()) {
			case DEATH_SHEET: death_sheet_screen(); break;
			case DEATH_GEAR: death_gear_screen(); break;
			case DEATH_MESSAGES: death_messages_screen(); break;
			case DEATH_HISTORY: native_knowledge_history(); break;
			case DEATH_SCORES: native_knowledge_scores(); break;
			case DEATH_NEW_GAME: play_again = get_check("Start a new character? "); break;
			case DEATH_QUIT: return;
			default: break;
		}
	}
}

void native_birth_init(void)
{
	event_add_handler(EVENT_ENTER_BIRTH, on_enter_birth, NULL);
	event_add_handler(EVENT_ENTER_GAME, dead_marker_clear, NULL);
	birth_hook = native_do_birth;
	death_hook = native_death_screen;
	tutorial_textblock_show_hook = native_tutorial_note;
	poem_hook = native_poem;
}
