/**
 * \file wiz-seeds.c
 * \brief The seed catalog: what a game's seed puts on each level
 *
 * For every depth and every visit up to a limit, the level the seed would give is generated and its notable
 * contents listed: artefacts, ego and out-of-depth items, forges, greater vaults, uniques and out-of-depth
 * monsters, and what those monsters carry and would drop.  The same seed on the same game, version and data
 * gives the same catalog, and the same levels in play.
 *
 * Levels are made in order, depth by depth and visit by visit, for a character who dives straight down and kills
 * each unique ("boss") where it is first met: once a level is made, the uniques on it are dead for the levels after,
 * and the artefacts in their loot have been made.  What else a game changes along the way (artefacts it has found,
 * the forge drought) is not tracked.
 *
 * This work is free software; you can redistribute it and/or modify it
 * under the terms of either:
 *
 * a) the GNU General Public License as published by the Free Software
 *    Foundation, version 2, or
 *
 * b) the "Angband licence":
 *    This software may be copied and distributed for educational, research,
 *    and not for profit purposes provided that this copyright and statement
 *    are included in all such copies.  Other copyrights may also apply.
 */
#include "angband.h"
#include "buildid.h"
#include "cave.h"
#include "game-world.h"
#include "gen-seed.h"
#include "generate.h"
#include "init.h"
#include "mon-util.h"
#include "monster.h"
#include "obj-chest.h"
#include "obj-desc.h"
#include "obj-make.h"
#include "obj-properties.h"
#include "obj-slays.h"
#include "project.h"
#include "player-abilities.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player.h"
#include "wizard.h"
#include "z-file.h"
#include "z-virt.h"

#include <stdarg.h>

/* How far into the dungeon an item or monster must be out of depth to be listed */
#define OOD_ITEM 3
#define OOD_MONSTER 5

/* The scratch floor a monster's drop is made on */
#define DROP_SIZE 21

/* The most artefacts, notable names or sites kept for one thing */
#define MAX_ARTS 16
#define MAX_NAMES 48
#define MAX_SITES 512

static bool notable_object(const struct object *obj, int depth)
{
	return obj->artifact || obj->ego || obj->kind->level >= depth + OOD_ITEM;
}

static bool notable_monster(const struct monster *mon, int depth)
{
	return rf_has(mon->race->flags, RF_UNIQUE) || mon->race->level >= depth + OOD_MONSTER;
}

/* ------------------------------------------------------------------------
 * Small text containers
 * ------------------------------------------------------------------------ */

/* The lines describing one level */
struct text {
	char **line;
	char **tag;       /* for an ego item's line: which item it is (kind and ego), else NULL */
	int *score;       /* for a tagged line: how good it is (the sum of its bonuses) */
	int n, cap;
};

static void text_add(struct text *t, const char *fmt, ...)
{
	char buf[2048];
	va_list vp;

	va_start(vp, fmt);
	(void)vstrnfmt(buf, sizeof(buf), fmt, vp);
	va_end(vp);
	if (t->n == t->cap) {
		t->cap = t->cap ? 2 * t->cap : 16;
		t->line = mem_realloc(t->line, (size_t)t->cap * sizeof(*t->line));
		t->tag = mem_realloc(t->tag, (size_t)t->cap * sizeof(*t->tag));
		t->score = mem_realloc(t->score, (size_t)t->cap * sizeof(*t->score));
	}
	t->tag[t->n] = NULL;
	t->score[t->n] = 0;
	t->line[t->n++] = string_make(buf);
}

static void text_free(struct text *t)
{
	for (int i = 0; i < t->n; i++) { string_free(t->line[i]); string_free(t->tag[i]); }
	mem_free(t->line);
	mem_free(t->tag);
	mem_free(t->score);
	*t = (struct text){ 0 };
}

/* Mark the line just added as an ego item, so that a repeat of it can be left out of the listing */
static void text_tag_ego(struct text *t, const struct object *obj)
{
	int score = obj->att + obj->evn + obj->dd * obj->ds + obj->pd * obj->ps;

	if (!obj->ego || obj->artifact || !t->n) return;
	for (int i = 0; i < OBJ_MOD_MAX; i++) score += obj->modifiers[i];
	t->tag[t->n - 1] = string_make(format("%s|%s", obj->kind->name, obj->ego->name));
	t->score[t->n - 1] = score;
}

/* Object names, joined with "; " by join_names() */
struct names {
	char *name[MAX_NAMES];
	int n;
};

static void names_add(struct names *l, const char *name)
{
	if (l->n < MAX_NAMES) l->name[l->n++] = string_make(name);
}

static void names_free(struct names *l)
{
	for (int i = 0; i < l->n; i++) string_free(l->name[i]);
	l->n = 0;
}

/* "a; b (x3); c": equal names next to each other are counted */
static void join_names(const struct names *l, char *buf, size_t size)
{
	buf[0] = '\0';
	for (int i = 0, j; i < l->n; i = j) {
		for (j = i; j < l->n && streq(l->name[j], l->name[i]); j++) ;
		if (i) my_strcat(buf, "; ", size);
		my_strcat(buf, l->name[i], size);
		if (j - i > 1) {
			char count[16];

			strnfmt(count, sizeof(count), " (x%d)", j - i);
			my_strcat(buf, count, size);
		}
	}
}

/**
 * Write an object's full name.  object_desc() describes the player's view of an object, which a freshly made
 * one lacks, so it describes a copy that is given a complete one; the object itself is not touched.
 */
static void object_name(char *name, size_t size, const struct object *obj)
{
	struct object view = *obj;
	struct object *known = object_new();

	object_copy(known, obj);
	view.known = known;
	object_desc(name, size, &view, ODESC_PREFIX | ODESC_FULL | ODESC_SPOIL, player);
	object_delete(NULL, NULL, &known);
}


/* Adds ", " and a trait to a list */
static void add_trait(char *buf, size_t size, const char *fmt, ...)
{
	char one[96];
	va_list vp;

	va_start(vp, fmt);
	(void)vstrnfmt(one, sizeof(one), fmt, vp);
	va_end(vp);
	if (buf[0]) my_strcat(buf, ", ", size);
	my_strcat(buf, one, size);
}

/**
 * What an object has that makes it better or worse than its plain kind: the modifiers it gives, flags (a sustain, free
 * action, a curse), resists and vulnerabilities, slays, brands and abilities, split into the good and the bad.
 * What the base kind has anyway (a lantern's light) is not repeated.
 */
static void object_traits(const struct object *obj, char *pros, char *cons, size_t size)
{
	pros[0] = cons[0] = '\0';
	for (int i = 0; i < OBJ_MOD_MAX; i++) {
		const struct obj_property *prop = lookup_obj_property(OBJ_PROPERTY_MOD, i);
		const random_value *base = &obj->kind->modifiers[i];
		const bool fixed = !base->dice && !base->sides && !base->m_bonus && base->base != SPECIAL_VALUE;
		const int v = obj->modifiers[i] - (fixed ? base->base : 0);

		if (!v || !prop || !prop->name || i == OBJ_MOD_DAMAGE_SIDES) continue;
		add_trait(v > 0 ? pros : cons, size, "%+d %s", v, prop->name);
	}
	for (int f = of_next(obj->flags, FLAG_START); f != FLAG_END; f = of_next(obj->flags, f + 1)) {
		const struct obj_property *prop = lookup_obj_property(OBJ_PROPERTY_FLAG, f);

		if (!prop || !prop->name || !prop->name[0] || of_has(obj->kind->flags, f)) continue;
		if (prop->subtype == OFT_BAD) add_trait(cons, size, "%s", prop->name);
		else if (prop->subtype != OFT_BASIC && prop->subtype != OFT_NONE) add_trait(pros, size, "%s", prop->name);
	}
	for (int i = 0; i < ELEM_MAX; i++) {
		const int level = obj->el_info[i].res_level, kind_level = obj->kind->el_info[i].res_level;

		if (level == kind_level) continue;
		if (level >= 3) add_trait(pros, size, "immune %s", projections[i].name);
		else if (level > 0) add_trait(pros, size, "resist %s", projections[i].name);
		else if (level < 0) add_trait(cons, size, "vulnerable to %s", projections[i].name);
	}
	char slaying[160] = "", branding[160] = "";
	for (int i = 1; i < z_info->slay_max; i++)
		if (obj->slays && obj->slays[i] && !(obj->kind->slays && obj->kind->slays[i])) {
			if (slaying[0]) my_strcat(slaying, "/", sizeof(slaying));
			my_strcat(slaying, slays[i].name, sizeof(slaying));
		}
	for (int i = 1; i < z_info->brand_max; i++)
		if (obj->brands && obj->brands[i] && !(obj->kind->brands && obj->kind->brands[i])) {
			if (branding[0]) my_strcat(branding, "/", sizeof(branding));
			my_strcat(branding, brands[i].name, sizeof(branding));
		}
	if (slaying[0]) add_trait(pros, size, "slays %s", slaying);
	if (branding[0]) add_trait(pros, size, "brand: %s", branding);
	for (const struct ability *a = obj->abilities; a; a = a->next)
		if (!obj->kind->abilities || !locate_ability(obj->kind->abilities, (struct ability *)a)) add_trait(pros, size, "%s", a->name);
}

/**
 * An object's full name, then what is good and bad about it: "a Hauberk of Blight (-2) [-4,2d5] <+2> = +2 stealth;
 * bad: hunger".
 */
static void object_line(char *line, size_t size, const struct object *obj)
{
	char pros[256], cons[256];

	object_name(line, size, obj);
	if (tval_is_melee_weapon(obj) || tval_is_launcher(obj)) {
		char weight[16];

		strnfmt(weight, sizeof(weight), " %d.%d lb", obj->weight / 10, obj->weight % 10);
		my_strcat(line, weight, size);
	}
	object_traits(obj, pros, cons, sizeof(pros));
	if (!pros[0] && !cons[0]) return;
	my_strcat(line, " = ", size);
	my_strcat(line, pros, size);
	if (pros[0] && cons[0]) my_strcat(line, "; ", size);
	if (cons[0]) {
		my_strcat(line, "bad: ", size);
		my_strcat(line, cons, size);
	}
}

/* A scratch floor to make drops on */
static struct chunk *scratch_floor(int depth)
{
	struct chunk *scratch = cave_new(DROP_SIZE, DROP_SIZE);

	scratch->depth = depth;
	for (int y = 0; y < DROP_SIZE; y++)
		for (int x = 0; x < DROP_SIZE; x++)
			square_set_feat(scratch, loc(x, y), FEAT_FLOOR);
	return scratch;
}

/* ------------------------------------------------------------------------
 * One level as text
 * ------------------------------------------------------------------------ */

/* A unique met on a level, and the artefacts in its loot: killing it makes those too */
struct site {
	const struct monster_race *race;
	int depth, visit;
	const struct artifact *art[MAX_ARTS];
	int n_art;
};

static void note_artefact(struct site *site, const struct object *obj)
{
	if (!site || !obj->artifact || site->n_art >= MAX_ARTS) return;
	site->art[site->n_art++] = obj->artifact;
}

/**
 * What the monster carries and what it would drop if it died now: made on a scratch floor from its drop seed.
 * The artefacts among them are noted in site.
 */
static void monster_loot(struct chunk *c, const struct monster *mon, struct names *carries, struct names *loot,
						 struct site *site)
{
	char name[160];
	struct monster copy = *mon;
	struct chunk *scratch = scratch_floor(c->depth);
	const struct loc centre = loc(DROP_SIZE / 2, DROP_SIZE / 2);

	for (const struct object *obj = mon->held_obj; obj; obj = obj->next) {
		if (!obj->kind) continue;
		object_line(name, sizeof(name), obj);
		names_add(carries, name);
		note_artefact(site, obj);
	}
	copy.held_obj = NULL;
	copy.grid = centre;
	drop_loot(scratch, &copy, centre, true);
	for (int y = 0; y < DROP_SIZE; y++)
		for (int x = 0; x < DROP_SIZE; x++)
			for (const struct object *obj = square_object(scratch, loc(x, y)); obj; obj = obj->next) {
				object_line(name, sizeof(name), obj);
				names_add(loot, name);
				note_artefact(site, obj);
			}
	cave_free(scratch);
}

/**
 * What a chest would hold if it were opened: made on a scratch floor from the chest's contents seed, which is the
 * same whenever it is opened.  Only what is notable is kept.
 */
static void chest_notables(const struct object *chest, int depth, struct names *held)
{
	char name[160];
	struct object copy = *chest;
	struct object *known = object_new();
	struct chunk *scratch = scratch_floor(depth);
	const struct loc centre = loc(DROP_SIZE / 2, DROP_SIZE / 2);

	object_copy(known, chest);
	copy.known = known;
	chest_make_contents(scratch, centre, &copy, chest->contents_seed);
	for (int y = 0; y < DROP_SIZE; y++)
		for (int x = 0; x < DROP_SIZE; x++)
			for (const struct object *obj = square_object(scratch, loc(x, y)); obj; obj = obj->next) {
				if (!notable_object(obj, depth)) continue;
				object_line(name, sizeof(name), obj);
				names_add(held, name);
			}
	object_delete(NULL, NULL, &known);
	cave_free(scratch);
}

/**
 * The notable contents of a level, one line each: items, chests (what is in them), forges, a greater vault, and
 * uniques ("boss") and out-of-depth monsters ("mon") with their loot.  The uniques are noted in sites.
 */
static void level_text(struct chunk *c, int depth, int visit, struct text *t, struct site *sites, int *n_sites)
{
	char name[160], carried[1024], dropped[1536];

	for (int y = 0; y < c->height; y++)
		for (int x = 0; x < c->width; x++)
			for (const struct object *obj = square_object(c, loc(x, y)); obj; obj = obj->next) {
				if (tval_is_chest(obj) && obj->pval != 0) {
					/* what is inside counts, whether or not the chest is itself notable */
					struct names held = { { NULL }, 0 };

					chest_notables(obj, depth, &held);
					if (held.n) {
						join_names(&held, dropped, sizeof(dropped));
						text_add(t, "chest (%d,%d): %s", x, y, dropped);
					} else if (notable_object(obj, depth)) {
						object_line(name, sizeof(name), obj);
						text_add(t, "item (%d,%d) %s", x, y, name);
					}
					names_free(&held);
					continue;
				}
				if (!notable_object(obj, depth)) continue;
				object_line(name, sizeof(name), obj);
				text_add(t, "item (%d,%d) %s", x, y, name);
				text_tag_ego(t, obj);
			}
	for (int y = 0; y < c->height; y++)
		for (int x = 0; x < c->width; x++)
			if (square_isforge(c, loc(x, y))) text_add(t, "forge (%d,%d)", x, y);
	if (c->vault_name && c->vault_name[0]) text_add(t, "vault %s", c->vault_name);

	for (int i = 1; i < cave_monster_max(c); i++) {
		const struct monster *mon = cave_monster(c, i);
		struct names carries = { { NULL }, 0 }, loot = { { NULL }, 0 };
		const bool unique = mon->race && rf_has(mon->race->flags, RF_UNIQUE);
		struct site *site = NULL;

		if (!mon->race || !notable_monster(mon, depth)) continue;
		if (unique && sites && *n_sites < MAX_SITES) {
			site = &sites[(*n_sites)++];
			*site = (struct site){ .race = mon->race, .depth = depth, .visit = visit };
		}
		monster_loot(c, mon, &carries, &loot, site);
		join_names(&carries, carried, sizeof(carried));
		join_names(&loot, dropped, sizeof(dropped));
		names_free(&carries);
		names_free(&loot);
		text_add(t, "%s %s (%d,%d)%s%s%s%s%s", unique ? "boss" : "mon", mon->race->name, mon->grid.x, mon->grid.y,
				 carried[0] || dropped[0] ? ":" : "",
				 carried[0] ? " carries " : "", carried,
				 dropped[0] ? (carried[0] ? ". Drops " : " drops ") : "", dropped);
	}
}

/**
 * How many of NarSil-Q's guaranteed forges (rules:forge-depths) a character diving straight down has
 * already been given when reaching this visit: one at the first level at or below 100', 300' and 500'.
 */
static int forges_given(int depth, int visit)
{
	int given = 0;

	for (int t = 2; t <= 10; t += 4) given += visit == 0 ? t < depth : t <= depth;
	return given;
}

/**
 * Generate the level for a depth and visit of the current seed and describe it.  The character is taken to have killed
 * every unique in `sites` (those met on the levels before this one): each is dead, and the artefacts in its loot have
 * been made.  The uniques met on this level are added to `sites`.
 */
static void make_level(const struct gen_baseline *baseline, int depth, int visit, struct text *t,
					   struct site *sites, int *n_sites)
{
	level_discard(player);
	gen_baseline_restore(player, baseline);
	for (int k = 0; k < *n_sites; k++) {
		r_info[sites[k].race->ridx].max_num = 0;
		for (int i = 0; i < sites[k].n_art; i++) mark_artifact_created(sites[k].art[i], true);
	}
	if (z_info->rule_forge_depths) player->fixed_forge_count = forges_given(depth, visit);
	player->depth = depth;
	player->level_visits[depth] = visit;
	player->turn = (depth == 1 && visit == 0) ? 0 : 1;
	prepare_next_level(player);
	level_text(cave, depth, visit, t, sites, n_sites);
}

/* ------------------------------------------------------------------------
 * A seed
 * ------------------------------------------------------------------------ */

/* Every level of a seed, depth 1 up and visit 1 up, as text */
struct seed_levels {
	struct text *level;
	int depths, visits;
};

static struct text *level_at(const struct seed_levels *s, int depth, int visit)
{
	return &s->level[(depth - 1) * s->visits + visit];
}

static void levels_free(struct seed_levels *s)
{
	for (int i = 0; i < s->depths * s->visits; i++) text_free(&s->level[i]);
	mem_free(s->level);
	*s = (struct seed_levels){ 0 };
}

/**
 * The listing of one level of a seed.  An ego item met before (the same kind and ego, on any earlier level of the
 * seed) is left out, unless this one is better: its bonuses add up to more than any so far.  `best` has a line per
 * ego item seen, with its best score.  A level with nothing left to say is not listed.
 */
static void put_level_listing(ang_file *f, int depth, int visit, const struct text *t, struct text *best)
{
	bool header = false;

	for (int i = 0; i < t->n; i++) {
		if (t->tag[i]) {
			int k = 0;

			while (k < best->n && !streq(best->line[k], t->tag[i])) k++;
			if (k < best->n) {
				if (t->score[i] <= best->score[k]) continue;
				best->score[k] = t->score[i];
			} else {
				text_add(best, "%s", t->tag[i]);
				best->score[best->n - 1] = t->score[i];
			}
		}
		if (!header) file_putf(f, "%d ft v%d\n", depth * 50, visit + 1);
		header = true;
		file_putf(f, "  %s\n", t->line[i]);
	}
}

/**
 * Write the catalog for the seeds first_seed to last_seed, one section each.
 */
void spoil_seeds(const char *fname, uint32_t first_seed, uint32_t last_seed, int max_depth, int visits)
{
	ang_file *f = file_open(fname, MODE_WRITE, FTYPE_TEXT);
	struct gen_baseline *baseline = gen_baseline_save(player);
	struct site *sites = mem_zalloc(MAX_SITES * sizeof(*sites));

	assert(first_seed >= 1 && first_seed <= last_seed);
	if (!f) {
		printf("spoil_seeds: could not write '%s'\n", fname);
		gen_baseline_free(baseline);
		mem_free(sites);
		return;
	}
	max_depth = MIN(max_depth, MIN(z_info->max_depth - 1, SEED_DEPTHS - 1));

	file_putf(f, "%s %s seed catalog\n", game_title(), buildver);
	if (first_seed == last_seed) {
		file_putf(f, "Seed %u", first_seed);
	} else {
		file_putf(f, "Seeds %u to %u", first_seed, last_seed);
	}
	file_putf(f, ", levels at 50 ft to %d ft, %d visit%s each (v1 is the first level made at a depth, v2 the second, ...)\n",
			  max_depth * 50, visits, visits == 1 ? "" : "s");
	file_putf(f, "A seed gives the same levels only on the same game, version and data.  Each level is listed as for\n"
				 "a character diving straight down, killing each unique where it is first met (it is gone from the\n"
				 "levels after, and so is its loot); levels with nothing\n"
				 "notable are left out.  An artefact can exist once per game, so the first one you see is the real one.  An ego\n"
				 "item met again on a later level is left out, unless this one has better bonuses than any before it.\n"
				 "  item (x,y)   an artefact, ego item or out-of-depth item      forge (x,y)   a forge\n"
				 "  chest (x,y)  what is in a chest (only the notable things)    vault NAME    a greater vault\n"
				 "  boss NAME    a unique, with what it carries and drops          mon NAME      an out-of-depth monster\n"
				 "A weapon or bow shows its weight, which is rolled for each one: Strength adds damage sides up to the\n"
				 "weight in pounds, and lighter weapons score critical hits more often.\n"
				 "After \" = \": what the item gives you (modifiers, sustains, resists, slays, abilities); \"bad:\" its drawbacks.\n");
	file_putf(f, "\n");

	for (uint32_t seed = first_seed; seed <= last_seed; seed++) {
		struct seed_levels levels = { .level = mem_zalloc((size_t)max_depth * visits * sizeof(struct text)),
									  .depths = max_depth, .visits = visits };
		int n_sites = 0;

		seed_game = seed;
		for (int depth = 1; depth <= max_depth; depth++)
			for (int visit = 0; visit < visits; visit++)
				make_level(baseline, depth, visit, level_at(&levels, depth, visit), sites, &n_sites);

		struct text seen_egos = { 0 };

		file_putf(f, "######## Seed %u\n", seed);
		for (int depth = 1; depth <= max_depth; depth++)
			for (int visit = 0; visit < visits; visit++) {
				const struct text *t = level_at(&levels, depth, visit);

				put_level_listing(f, depth, visit, t, &seen_egos);
			}
		file_putf(f, "\n");
		text_free(&seen_egos);
		levels_free(&levels);
	}
	file_close(f);
	level_discard(player);
	gen_baseline_restore(player, baseline);
	gen_baseline_free(baseline);
	mem_free(sites);
}

/* ------------------------------------------------------------------------
 * The best finds only (the apps' seed page)
 * ------------------------------------------------------------------------ */

/* The biggest "+N" in an item's effects: what stat or skill it raises the most */
static int biggest_bonus(const char *effect)
{
	int best = 0;

	for (const char *c = effect; (c = strchr(c, '+')); c++)
		if (c[1] >= '0' && c[1] <= '9') best = MAX(best, atoi(c + 1));
	return best;
}

/* Whether a listed item is worth a look: an artefact, a light or a pair of boots of Speed, a bow of Radiance, or an ego
 * item with a real bonus (+2 or more); cursed things never are */
static bool best_item(const char *text)
{
	static const char *const named[] = { "Feanorian Lamp", "Lesser Jewel", "of Speed", "of Radiance", "of Brilliance",
		"Gloves of Archery", "Ring of Strength", "Ring of Dexterity", "of Hador's House" };
	const char *const effect = strstr(text, " = ");

	if (prefix(text, "the ")) return true;
	if (strstr(text, "{cursed}")) return false;
	for (size_t i = 0; i < N_ELEMENTS(named); i++) if (strstr(text, named[i])) return true;
	return effect && biggest_bonus(effect) >= 2;
}

/* The items of a "; "-separated list that are worth a look, joined the same way; how many */
static int best_of(const char *list, char *out, size_t cap)
{
	char copy[2048];
	char *items[64];
	int n = 0, kept = 0;

	my_strcpy(copy, list, sizeof(copy));
	out[0] = '\0';
	for (char *c = copy; c && n < 64;) {
		char *const sep = strstr(c, "; ");

		if (sep) *sep = '\0';
		if (prefix(c, "bad:") && n) {
			/* a drawback belongs to the item before it */
			size_t at = strlen(items[n - 1]);

			items[n - 1][at] = ';';
			items[n - 1][at + 1] = ' ';
			memmove(items[n - 1] + at + 2, c, strlen(c) + 1);
			if (!sep) break;
			c = sep + 2;
			continue;
		}
		items[n++] = c;
		c = sep ? sep + 2 : NULL;
	}
	for (int i = 0; i < n; i++) {
		if (!best_item(items[i])) continue;
		if (kept++) my_strcat(out, "; ", cap);
		my_strcat(out, items[i], cap);
	}
	return kept;
}

/* One listing line cut down to the best finds: false if nothing of it is left */
static bool best_line(const char *line, char *out, size_t cap)
{
	const char *const kind = line + 2;
	const char *const after = strstr(line, "): ");

	if (prefix(kind, "forge") || prefix(kind, "vault")) { my_strcpy(out, line, cap); return true; }
	if (prefix(kind, "item")) {
		const char *const text = strstr(line, ") ");

		if (!text || !best_item(text + 2)) return false;
		my_strcpy(out, line, cap);
		return true;
	}
	if (prefix(kind, "chest") && after) {
		char list[2048];

		if (!best_of(after + 3, list, sizeof(list))) return false;
		strnfmt(out, cap, "%.*s%s", (int)(after + 3 - line), line, list);
		return true;
	}
	if ((prefix(kind, "boss") || prefix(kind, "mon")) && after) {
		char carries[1024] = "", loot[1536] = "", c_best[1024] = "", d_best[1536] = "";
		const char *const have = strstr(after + 3, "carries ");
		const char *const lose = strstr(after + 3, "rops ");

		if (have) {
			const char *const end = strstr(have, ". Drops ");

			my_strcpy(carries, have + 8, MIN(sizeof(carries), end ? (size_t)(end - have - 8) + 1 : sizeof(carries)));
		}
		if (lose) my_strcpy(loot, lose + 5, sizeof(loot));
		best_of(carries, c_best, sizeof(c_best));
		best_of(loot, d_best, sizeof(d_best));
		if (!c_best[0] && !d_best[0]) return false;
		strnfmt(out, cap, "%.*s%s%s%s%s%s", (int)(after + 3 - line), line, c_best[0] ? "carries " : "", c_best,
				c_best[0] && d_best[0] ? ". Drops " : (d_best[0] ? "drops " : ""), d_best, "");
		return true;
	}
	return false;
}

/**
 * The catalog of one seed as text, without the legend: what the seed gives on levels 1 to max_depth, `visits` visits
 * each.  For the apps' seed page, which shows it before a game begins.  The caller frees the result; the game's own
 * seed is left as it was.
 */
char *seed_summary(uint32_t seed, int max_depth, int visits, bool best_only)
{
	char path[1024];
	const uint32_t game_seed = seed_game;
	size_t len = 0, cap = 4096;
	char *out = mem_zalloc(cap);

	/* Every flavour is named for the listing, and the game's own knowledge is put back after */
	bool *const aware = mem_zalloc((size_t)z_info->k_max * sizeof(bool));

	for (int i = 0; i < z_info->k_max; i++) aware[i] = k_info[i].aware;
	flavor_set_all_aware();
	path_build(path, sizeof(path), ANGBAND_DIR_USER, "seed-summary.tmp");
	spoil_seeds(path, seed, seed, max_depth, visits);
	for (int i = 0; i < z_info->k_max; i++) k_info[i].aware = aware[i];
	mem_free(aware);
	seed_game = game_seed;

	ang_file *const f = file_open(path, MODE_READ, FTYPE_TEXT);
	if (f) {
		char line[2048], heading[64] = "", shown[2048];
		bool body = false;

		while (file_getl(f, line, sizeof(line))) {
			const char *text = line;

			if (!body) { body = prefix(line, "######## Seed"); continue; }
			if (best_only) {
				if (line[0] != ' ') { my_strcpy(heading, line, sizeof(heading)); continue; }
				if (!best_line(line, shown, sizeof(shown))) continue;
				text = shown;
			}
			for (int pass = 0; pass < 2; pass++) {
				const char *const put = pass ? text : heading;
				const size_t n = strlen(put) + 1;

				if (!pass && !heading[0]) continue;
				if (len + n + 1 > cap) { cap = (len + n + 1) * 2; out = mem_realloc(out, cap); }
				memcpy(out + len, put, n - 1);
				out[len + n - 1] = '\n';
				len += n;
				out[len] = '\0';
				if (!pass) heading[0] = '\0';
			}
		}
		file_close(f);
	}
	file_delete(path);
	return out;
}
