import Foundation
import UIKit

/// Discover the sheets bundled for the selected game, using the same folder convention as Android.
enum Tilesets {
    struct Set {
        let id: String
        let name: String
        let url: URL
    }

    private static let names = ["microchasm": "MicroChasm", "narsil": "NarSil flat",
                                "iron-and-ash": "Iron and Ash", "elven-manuscript": "Elven Manuscript", "painted-legend": "Painted Legend",
                                "spirit-haunted": "Spirit-Haunted"]
    static var available: [Set] {
        let root = GameLauncher.libDir.appendingPathComponent("tiles")
        let folders = (try? FileManager.default.contentsOfDirectory(at: root, includingPropertiesForKeys: nil)) ?? []
        return folders.compactMap { folder in
            let files = (try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil)) ?? []
            guard let sheet = files.sorted(by: { $0.lastPathComponent < $1.lastPathComponent }).first(where: {
                ["png", "webp"].contains($0.pathExtension.lowercased())
            }) else { return nil }
            let id = folder.lastPathComponent
            return Set(id: id, name: names[id] ?? id.capitalized, url: sheet)
        }.sorted { a, b in
            if a.id == "microchasm" { return b.id != "microchasm" }
            if b.id == "microchasm" { return false }
            return a.name < b.name
        }
    }

    /// The set's autotile.txt (`kind:piece:row:col[:variants]` per line) as "kind:piece" -> (tile, variants); empty when it has none.
    static func autotiles(_ id: String) -> [String: (tile: Int, variants: Int)] {
        let sets = available
        guard let set = sets.first(where: { $0.id == id }) ?? sets.first,
              let text = try? String(contentsOf: set.url.deletingLastPathComponent().appendingPathComponent("autotile.txt"), encoding: .utf8) else { return [:] }
        var out = [String: (tile: Int, variants: Int)]()
        for line in text.split(whereSeparator: \.isNewline) {
            let f = line.trimmingCharacters(in: .whitespaces).split(separator: ":", omittingEmptySubsequences: false).map(String.init)
            guard f.count >= 4, !f[0].hasPrefix("#"), let row = Int(f[2]), let col = Int(f[3]) else { continue }
            out["\(f[0]):\(f[1])"] = ((row << 8) | col, f.count > 4 ? Int(f[4]) ?? 1 : 1)
        }
        return out
    }

    static func load(_ id: String) -> UIImage? {
        let sets = available
        guard let set = sets.first(where: { $0.id == id }) ?? sets.first else { return nil }
        guard let image = UIImage(contentsOfFile: set.url.path), let cg = image.cgImage,
              cg.width > 0, cg.width % 32 == 0,
              (cg.height == cg.width / 32 * 17 || cg.height == cg.width / 32 * 18) else { return nil }
        return image
    }
}
