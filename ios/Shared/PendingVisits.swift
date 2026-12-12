import Foundation

enum PendingVisits {
    private struct Visit: Codable {
        let id: UUID
        let writer: String
        let timestamp: Int64
        let url: String
    }

    private static var allowed: Bool {
        guard let prefs = VisitStore.settings else { return false }
        return prefs.bool(forKey: "enabled") && prefs.bool(forKey: "retry")
    }

    // Serialize short local transactions across the app and extension. Never hold
    // this coordinator while waiting for the iCloud file provider.
    private static func transaction(_ change: (inout [Visit]) -> Bool) -> Bool {
        let fm = FileManager.default
        guard let group = fm.containerURL(forSecurityApplicationGroupIdentifier: "group.org.omegamalkior.SafariTwo") else { return false }
        var folder = group.appendingPathComponent("PendingVisits", isDirectory: true)
        do {
            try fm.createDirectory(at: folder, withIntermediateDirectories: true)
            var values = URLResourceValues()
            values.isExcludedFromBackup = true
            try folder.setResourceValues(values)
        } catch { return false }
        let file = folder.appendingPathComponent("pending.json")
        var error: NSError?
        var ok = false
        NSFileCoordinator().coordinate(writingItemAt: file, options: [], error: &error) { dest in
            do {
                let exists = fm.fileExists(atPath: dest.path)
                var rows = [Visit]()
                if exists {
                    rows = try JSONDecoder().decode([Visit].self, from: Data(contentsOf: dest))
                }
                if change(&rows) {
                    if rows.isEmpty {
                        if exists { try fm.removeItem(at: dest) }
                    } else {
                        try JSONEncoder().encode(rows).write(to: dest, options: [.atomic, .completeFileProtection])
                    }
                }
                ok = true
            } catch { ok = false }
        }
        return ok && error == nil
    }

    static func send(_ raw: String) -> (saved: Bool, status: String) {
        let failed = (false, "Could not write last visit")
        guard let prefs = VisitStore.settings, prefs.bool(forKey: "enabled"),
              let writer = prefs.string(forKey: "writer"), UUID(uuidString: writer) != nil,
              VisitStore.valid(raw) != nil else { return failed }
        let stamp = Int64(Date().timeIntervalSince1970 * 1_000_000)
        if VisitStore.append(raw, timestamp: stamp, writer: writer) { return (true, "Last visit written") }
        guard allowed else { return failed }
        var queued = false
        let saved = transaction { rows in
            guard allowed, rows.count < 256, prefs.string(forKey:"writer") == writer else { return false }
            rows.append(Visit(id: UUID(), writer: writer, timestamp: stamp, url: raw))
            queued = true
            return true
        }
        return saved && queued ? (false, "Last visit queued for retry") : failed
    }

    static func discard() {
        if !transaction({ rows in rows.removeAll(); return true }) {
            VisitStore.settings?.set("Could not clear pending visits", forKey:"status")
        }
    }

    static func flush() -> Int {
        guard allowed else { return 0 }
        var batch = [Visit]()
        guard transaction({ rows in batch = Array(rows.prefix(16)); return false }) else {
            VisitStore.settings?.set("Could not read pending visits", forKey:"status")
            return 0
        }
        guard !batch.isEmpty else { return 0 }
        var sent = Set<UUID>()
        for visit in batch {
            guard allowed, VisitStore.append(visit.url, timestamp: visit.timestamp, writer: visit.writer, retrying: true) else { break }
            sent.insert(visit.id)
        }
        var count = batch.count
        if transaction({ rows in
            rows.removeAll { sent.contains($0.id) }
            count = rows.count
            return !sent.isEmpty
        }) && !sent.isEmpty {
            VisitStore.settings?.set("Retried \(sent.count) local visits", forKey:"status")
        }
        return count
    }
}
