import Foundation

enum VisitStore {
    static var settings: UserDefaults? { UserDefaults(suiteName: "group.org.omegamalkior.SafariTwo") }
    static var root: URL? {
        FileManager.default.url(forUbiquityContainerIdentifier: "iCloud.org.omegamalkior.SafariTwo")?
            .appendingPathComponent("Documents/Visits", isDirectory: true)
    }

    static func valid(_ raw: String) -> URL? {
        guard raw.utf8.count <= 8192, !raw.contains("\\"),
              !raw.unicodeScalars.contains(where: { $0.value <= 32 || $0.value == 127 }),
              let url = URL(string: raw), ["http", "https"].contains(url.scheme?.lowercased() ?? ""),
              url.host?.isEmpty == false, url.user == nil, url.password == nil else { return nil }
        return url
    }

    // Keep the original event time across retries so replays cannot outrank newer visits.
    static func append(_ raw: String, timestamp: Int64, writer: String, retrying: Bool = false) -> Bool {
        guard let prefs = settings, prefs.bool(forKey: "enabled"),
              let id = prefs.string(forKey: "writer"), id == writer, UUID(uuidString: id) != nil,
              let url = valid(raw), let dir = root else { return false }
        do { try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true) }
        catch { return false }
        let file = dir.appendingPathComponent("s2-ios-\(id).tsv")
        let row = Data("\(timestamp)\t\(url.absoluteString)\n".utf8)
        var saved = false
        var error: NSError?
        NSFileCoordinator().coordinate(writingItemAt: file, options: [], error: &error) { dest in
            guard prefs.bool(forKey: "enabled"), prefs.string(forKey:"writer") == writer,
                  !retrying || prefs.bool(forKey:"retry") else { return }
            do {
                if !FileManager.default.fileExists(atPath: dest.path) {
                    try row.write(to: dest, options: .withoutOverwriting)
                } else {
                    let handle = try FileHandle(forWritingTo: dest)
                    defer { try? handle.close() }
                    let size = try handle.seekToEnd()
                    guard size + UInt64(row.count) <= 32 * 1024 * 1024 else { return }
                    try handle.write(contentsOf: row)
                    try handle.synchronize()
                }
                saved = true
            } catch { saved = false }
        }
        return saved && error == nil
    }

    static func recent() throws -> [URL] {
        guard let dir = root else { throw CocoaError(.fileReadNoPermission) }
        let fm = FileManager.default
        try fm.createDirectory(at: dir, withIntermediateDirectories: true)
        let files = try fm.contentsOfDirectory(at: dir, includingPropertiesForKeys: [.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey])
        var latest = [URL:Int64]()
        for file in files.filter({ $0.lastPathComponent.hasPrefix("s2-") && $0.pathExtension == "tsv" }).prefix(64) {
            guard let props = try? file.resourceValues(forKeys: [.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey]) else { continue }
            guard props.isRegularFile == true, props.isSymbolicLink != true,
                  let n = props.fileSize, n <= 32 * 1024 * 1024 else { continue }
            try? fm.startDownloadingUbiquitousItem(at: file)
            var error: NSError?
            var tail: Data?
            NSFileCoordinator().coordinate(readingItemAt: file, options: [], error: &error) { dest in
                guard let reader = try? FileHandle(forReadingFrom: dest) else { return }
                defer { try? reader.close() }
                do {
                    let end = try reader.seekToEnd()
                    try reader.seek(toOffset: end > 524288 ? end - 524288 : 0)
                    tail = try reader.read(upToCount: 524288)
                } catch { return }
            }
            guard error == nil, let data = tail else { continue }
            for row in String(decoding: data, as: UTF8.self).components(separatedBy:"\n").dropLast().suffix(500) {
                let v = row.split(separator:"\t", maxSplits:1)
                guard v.count == 2, let t = Int64(v[0]), t > 0, t <= Int64(Date().timeIntervalSince1970 * 1_000_000) + 86_400_000_000, let url = valid(String(v[1])) else { continue }
                latest[url] = max(latest[url] ?? 0,t)
            }
        }
        return latest.sorted { $0.value > $1.value }.prefix(200).map { $0.key }
    }
}
