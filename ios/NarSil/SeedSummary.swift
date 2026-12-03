import SwiftUI

/// A thing a seed puts on a level: what it is, its name, where, and what it gives (label, text) beneath.
struct SeedEntry { let kind: String, title: String, at: String; let lines: [(String, String)] }
/// One level of a seed's summary.
struct SeedLevel { let heading: String; let entries: [SeedEntry] }

private func seedItems(_ text: String) -> [String] {
    text.components(separatedBy: "; ").reduce(into: [String]()) { acc, s in
        if s.hasPrefix("bad:"), !acc.isEmpty { acc[acc.count - 1] += "; " + s } else { acc.append(s) }
    }
}

private func seedNamed(_ text: String) -> (String, String) {
    guard let r = text.range(of: " = ") else { return (text, "") }
    return (String(text[..<r.lowerBound]), String(text[r.upperBound...]))
}

private func firstMatch(_ pattern: String, _ s: String) -> [String]? {
    guard let re = try? NSRegularExpression(pattern: pattern), let m = re.firstMatch(in: s, range: NSRange(s.startIndex..., in: s)) else { return nil }
    return (0..<m.numberOfRanges).map { i in Range(m.range(at: i), in: s).map { String(s[$0]) } ?? "" }
}

/// The catalog's text for one seed (seed_summary), as levels of entries.
func parseSeedSummary(_ lines: [String]) -> [SeedLevel] {
    var levels: [SeedLevel] = []
    var heading = ""
    var entries: [SeedEntry] = []
    func flush() { if !heading.isEmpty { levels.append(SeedLevel(heading: heading, entries: entries)) }; entries = [] }
    for l in lines {
        if let m = firstMatch(#"^(\d+) ft v(\d+)$"#, l) {
            flush()
            let visit = Int(m[2]) ?? 1
            heading = "\(m[1]) ft" + (visit > 1 ? " \u{00b7} visit \(visit)" : "")
            continue
        }
        let body = l.trimmingCharacters(in: .whitespaces)
        let kind = body.split(separator: " ", maxSplits: 1).first.map(String.init) ?? ""
        let rest = body.split(separator: " ", maxSplits: 1).dropFirst().first.map(String.init) ?? ""
        switch kind {
        case "item":
            if let p = firstMatch(#"^\((\d+),(\d+)\):? ?(.*)$"#, rest) {
                let (name, effect) = seedNamed(p[3])
                entries.append(SeedEntry(kind: "item", title: name, at: "(\(p[1]),\(p[2]))", lines: effect.isEmpty ? [] : [("", effect)]))
            }
        case "chest":
            if let p = firstMatch(#"^\((\d+),(\d+)\):? ?(.*)$"#, rest) {
                entries.append(SeedEntry(kind: "chest", title: "Chest", at: "(\(p[1]),\(p[2]))", lines: seedItems(p[3]).map { s in
                    let n = seedNamed(s); return ("", n.1.isEmpty ? n.0 : n.0 + " = " + n.1) }))
            }
        case "forge":
            if let p = firstMatch(#"^\((\d+),(\d+)\)"#, rest) { entries.append(SeedEntry(kind: "forge", title: "Forge", at: "(\(p[1]),\(p[2]))", lines: [])) }
        case "vault":
            entries.append(SeedEntry(kind: "vault", title: rest, at: "", lines: []))
        case "boss", "mon":
            if let m = firstMatch(#"^(.*?) \((\d+),(\d+)\):? ?(.*)$"#, rest) {
                let tail = m[4]
                var out: [(String, String)] = []
                if let c = firstMatch(#"carries (.*?)(?:\. [Dd]rops|$)"#, tail) {
                    out += seedItems(c[1]).map { s in let n = seedNamed(s); return ("carries", n.1.isEmpty ? n.0 : n.0 + " = " + n.1) }
                }
                if let d = firstMatch(#"[Dd]rops (.*)$"#, tail) {
                    out += seedItems(d[1]).map { s in let n = seedNamed(s); return ("drops", n.1.isEmpty ? n.0 : n.0 + " = " + n.1) }
                }
                entries.append(SeedEntry(kind: kind, title: m[1], at: "(\(m[2]),\(m[3]))", lines: out))
            }
        default: break
        }
    }
    flush()
    return levels
}

private func seedColour(_ kind: String, artefact: Bool) -> Color {
    switch kind {
    case "boss": return Palette.bad
    case "mon", "forge": return Color(rgb: 0xFFB74D)
    case "vault": return Palette.verse
    case "chest": return Palette.summary
    default: return artefact ? Palette.gold : Color(rgb: 0xE6E6EA)
    }
}

/// A seed's summary: one block per level, a coloured tag and name for each thing on it, and what it gives beneath.
struct SeedSummaryView: View {
    let lines: [String]

    var body: some View {
        let levels = parseSeedSummary(lines)
        if levels.isEmpty {
            Text("Nothing notable.").font(.system(size: 13)).foregroundColor(Palette.sub)
        } else {
            VStack(spacing: 10) {
                ForEach(Array(levels.enumerated()), id: \.offset) { _, level in
                    VStack(alignment: .leading, spacing: 6) {
                        Text(level.heading).font(.system(size: 14, weight: .semibold)).foregroundColor(Palette.gold)
                        ForEach(Array(level.entries.enumerated()), id: \.offset) { _, e in
                            let artefact = e.title.hasPrefix("the ")
                            let colour = seedColour(e.kind, artefact: artefact)
                            VStack(alignment: .leading, spacing: 1) {
                                HStack(alignment: .firstTextBaseline, spacing: 8) {
                                    Text(e.kind.uppercased()).font(.system(size: 10, weight: .bold)).foregroundColor(colour)
                                    (Text(e.title).foregroundColor(colour).fontWeight(artefact || e.kind == "boss" ? .semibold : .regular)
                                        + Text(e.at.isEmpty ? "" : "  \(e.at)").font(.system(size: 11)).foregroundColor(Palette.sub))
                                        .font(.system(size: 13))
                                }
                                ForEach(Array(e.lines.enumerated()), id: \.offset) { _, line in
                                    let n = seedNamed(line.1)
                                    (Text(line.0.isEmpty ? "" : "\(line.0) ").foregroundColor(Palette.sub)
                                        + (e.kind == "item" ? Text(line.1).foregroundColor(Palette.summary)
                                           : Text(n.0).foregroundColor(n.0.hasPrefix("the ") ? Palette.gold : Palette.body)
                                             + Text(n.1.isEmpty ? "" : "  \(n.1)").foregroundColor(Palette.summary)))
                                        .font(.system(size: 12)).padding(.leading, 30)
                                }
                            }
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading).padding(10)
                    .background(Color.white.opacity(0.08)).clipShape(RoundedRectangle(cornerRadius: 8))
                }
            }
        }
    }
}
