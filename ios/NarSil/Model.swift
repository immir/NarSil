import Foundation

/// What the game publishes, as the UI's types.  Mirrors GameState.kt (Android); Parse.swift fills them.

struct Point: Equatable { let x: Int; let y: Int }

struct Item: Equatable {
    let index: Int, section: Int
    let label: Character
    let glyph: Int, attr: Int, weightTenthsLb: Int
    let name: String
    /// 0 ordinary, 1 known ego item, 2 known artefact.
    var special = 0
}
struct PackAction: Equatable { let index: Int; let valid: Bool; let label: String }
struct Target: Equatable { let x: Int, y: Int; let inRange: Bool; let name: String }
struct Message: Equatable { let attr: Int, count: Int; let text: String }
struct Neighbour: Equatable { let dir: Int, x: Int, y: Int; let what: String }
struct Choice: Equatable { let index: Int; let label: String, description: String }
struct Skill: Equatable { let index: Int; let name: String; let base: Int, total: Int, spent: Int, nextCost: Int }

struct SmithItem: Equatable { let name: String; let difficulty: Int, max: Int; let drains: Bool; let turns: Int, turnsLeft: Int }
struct SmithCost: Equatable { let label: String; let state: Int }
struct SmithOption: Equatable { let index: Int, state: Int; let label: String, detail: String }

enum KnowRow: Equatable {
    case group(String)
    case entry(index: Int, glyph: Int, attr: Int, name: String, note: String)
}

enum OptionRow: Equatable {
    case heading(String)
    case toggle(answer: Int, on: Bool, locked: Bool, description: String, name: String)
    case number(base: Int, label: String, value: Int, min: Int, max: Int, detail: String)
    case link(answer: Int, label: String, detail: String)
}

struct ScreenOption: Equatable { let index: Int, state: Int; let label: String, summary: String, description: String }
struct BirthStat: Equatable {
    let index: Int; let name: String
    let value: Int, spent: Int, nextCost: Int
    let canSell: Bool, canBuy: Bool
}
struct NamedValue: Equatable { let name: String; let value: String }

struct Ability: Equatable {
    let index: Int, skill: Int, state: Int, points: Int, cost: Int
    let prereqs: String, name: String, description: String
}
/// A skill tab: abilities need `base` points (without stat or equipment modifiers).
struct AbilitySkill: Equatable { let name: String; let base: Int, total: Int }

struct Monster: Equatable { let name: String, state: String, recall: String }
struct SheetRow: Equatable { let label: String, value: String; let attr: Int; let detail: String }
struct SheetSection: Equatable { var title: String; var rows: [SheetRow]; var text: String? }
struct LookEntry: Equatable { let x: Int, y: Int; let summary: String }

/// Read-only descriptions the player asked for; dismissable, the game is not waiting on them.
enum Info: Equatable {
    case inspect(x: Int, y: Int, monster: Monster?, objects: [String], terrain: String?, targetable: Bool, isTarget: Bool)
    case lookList([LookEntry], monstersOnly: Bool)
    case character([SheetSection])
}

struct ItemsPrompt: Equatable { let title: String; let items: [Item] }
/// The whole pack; `expanded` (an item index, or -1) shows its actions and description.
struct PackPrompt: Equatable {
    let expanded: Int, focus: Int, weight: Int, limit: Int
    let items: [Item]
    let actions: [PackAction]
    let description: String
    let resumed: Bool
    /// The expanded item's object kind if it can be pinned as a quick slot, else -1.
    var kind = -1
}

/// A pinned object kind on the action bar: how many are carried, and its short name.
struct QuickSlot: Equatable { let kind: Int, count: Int; let name: String }

/// The kinds pinned to the action bar (Pack → an item → Pin to bar), kept by the app as "k,k,k" in UserDefaults.
enum QuickPins {
    static let key = "quickKinds"
    static let actsKey = "quickActs"  // pinned commands, the same encoding
    static func decode(_ s: String) -> [Int] { s.split(separator: ",").compactMap { Int($0) } }
    static func encode(_ k: [Int]) -> String { k.map(String.init).joined(separator: ",") }
    /// Pins `kind`, or unpins it; pinning a fifth drops the oldest.
    static func toggled(_ s: String, _ kind: Int) -> String {
        let k = decode(s)
        return encode(k.contains(kind) ? k.filter { $0 != kind } : Array((k + [kind]).suffix(NB.QUICK_MAX)))
    }
}
struct AimPrompt: Equatable { let range: Int; let current: Point?; let targets: [Target] }
struct DirectionPrompt: Equatable { let allowHere: Bool; let neighbours: [Neighbour] }
struct ChoicePrompt: Equatable { let title: String; let options: [Choice] }
struct SkillsPrompt: Equatable { let expLeft: Int; let skills: [Skill] }
struct SmithPrompt: Equatable {
    let view: String, title: String
    let notes: [String]
    let item: SmithItem?
    let costs: [SmithCost]
    let description: [String]
    let options: [SmithOption]
}
/// The knowledge browser: `rows` in order; `expanded` (an entry index or -1) has `text`.
struct KnowledgePrompt: Equatable {
    let view: String, title: String
    let expanded: Int
    let rows: [KnowRow]
    let text: String
    let actions: [(Int, String)]
    static func == (a: KnowledgePrompt, b: KnowledgePrompt) -> Bool {
        a.view == b.view && a.title == b.title && a.expanded == b.expanded && a.rows == b.rows && a.text == b.text
            && a.actions.map { "\($0.0)\t\($0.1)" } == b.actions.map { "\($0.0)\t\($0.1)" }
    }
}
/// How many (e.g. of a stack to drop): 0...max, starting at `initial`.
struct QuantityPrompt: Equatable { let title: String; let max: Int, initial: Int }
struct OptionsPrompt: Equatable { let page: String, title: String; let rows: [OptionRow] }
struct TextPrompt: Equatable {
    let title: String, initial: String; let maxBytes: Int; let random: Bool
    var seed: SeedPage? = nil
}
/// The seed prompt's page: whether the summary is shown, how far it reaches, and its lines.
struct SeedPage: Equatable { let show: Bool; let depth: Int, visits: Int; let best: Bool; let summary: [String] }
struct ScreenPrompt: Equatable {
    let stage: String, title: String
    let paragraphs: [String]
    let options: [ScreenOption]
    let stats: [BirthStat]
    let pointsLeft: Int, pointsTotal: Int
    let skills: [NamedValue], combat: [NamedValue]
    let verse: [String]
}
struct AbilitiesPrompt: Equatable { let expLeft: Int; let skills: [AbilitySkill]; let abilities: [Ability] }

/// The game's open question; mirrors enum nb_prompt_kind.
enum Prompt: Equatable {
    case items(ItemsPrompt)
    case pack(PackPrompt)
    case check(String)
    case aim(AimPrompt)
    case direction(DirectionPrompt)
    case choice(ChoicePrompt)
    case skills(SkillsPrompt)
    case smith(SmithPrompt)
    case knowledge(KnowledgePrompt)
    case quantity(QuantityPrompt)
    case character([SheetSection])
    case options(OptionsPrompt)
    case text(TextPrompt)
    case screen(ScreenPrompt)
    case abilities(AbilitiesPrompt)
}

struct Foe: Equatable { let x: Int, y: Int; let name: String; let healthPct: Int, stance: Int, morale: Int }

struct Status: Equatable {
    var hp = 0, maxHp = 0, voice = 0, maxVoice = 0, depth = 0, exp = 0, context = 0
    var foe: Foe?
    var newExp = 0, hpWarn = 0
    var autoMore = false
    var threats = 0, threatsAlert = 0, threatNearest = 0
    /// Turns of light left, or -1 when there is no light source to count.
    var lightTurns = -1
    /// The shallowest level the depth clock now allows going up to.
    var minDepth = 0
    var feelSeq = 0
    var feelBits = 0

    func has(_ flag: Int) -> Bool { context & flag != 0 }
    /// Below the game's hitpoint warning (tenths of maximum health).
    var lowHp: Bool { maxHp > 0 && hpWarn > 0 && hp * 10 < maxHp * hpWarn }
}
