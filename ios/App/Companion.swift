import SwiftUI

@main
struct Companion: App {
    var body: some Scene { WindowGroup { HistoryView() } }
}

struct HistoryView: View {
    @State private var enabled = VisitStore.settings?.bool(forKey:"enabled") ?? false
    @State private var retry = VisitStore.settings?.bool(forKey:"retry") ?? false
    @State private var waiting = 0
    @State private var links = [URL]()
    @State private var status = ""
    @State private var loading = false
    @Environment(\.scenePhase) private var phase

    @MainActor func refresh() async {
        guard !loading else { return }
        loading = true
        defer { loading = false }
        waiting = await Task.detached(priority:.utility) { PendingVisits.flush() }.value
        do {
            links = try await Task.detached(priority:.utility) { try VisitStore.recent() }.value
            status = VisitStore.settings?.string(forKey:"status") ?? "No local writes yet"
        } catch { status = "Check iCloud Drive and refresh." }
    }

    var body: some View {
        NavigationStack {
            List {
                Section {
                    Toggle("Send Safari visits", isOn: $enabled)
                        .onChange(of: enabled) { value in
                            guard let prefs = VisitStore.settings else { enabled=false; return }
                            if value && prefs.string(forKey:"writer") == nil {
                                prefs.set(UUID().uuidString, forKey:"writer")
                            }
                            prefs.set(value, forKey:"enabled")
                            if !value {
                                retry = false
                                prefs.set(false, forKey:"retry")
                                PendingVisits.discard()
                                waiting = 0
                            }
                        }
                    Toggle("Retry failed sends on this device", isOn: $retry)
                        .disabled(!enabled)
                        .onChange(of: retry) { value in
                            VisitStore.settings?.set(value && enabled, forKey:"retry")
                            if !value { PendingVisits.discard(); waiting = 0 }
                        }
                    if waiting > 0 { Text("Waiting to send: \(waiting)") }
                } footer: {
                    Text("Also enable the extension in Safari. Full URLs, including search terms and private links, are saved as readable files in iCloud Drive. Keep the extension off in Private Browsing. Retries store up to 256 failed URLs locally until the companion can send them. Turn off retries before changing iCloud accounts to discard pending visits. Existing cloud files remain.")
                }
                Section("Recent visits") {
                    Text(status).font(.caption).foregroundStyle(.secondary)
                    ForEach(links, id:\.self) { url in
                        Link(destination:url) {
                            VStack(alignment:.leading) {
                                Text(url.host ?? "").font(.headline)
                                Text(url.path).lineLimit(1).font(.caption).foregroundStyle(.secondary)
                            }
                        }
                    }
                }
            }
            .navigationTitle("Safari 2.0")
            .refreshable { await refresh() }
            .task(id:phase) {
                while phase == .active && !Task.isCancelled {
                    await refresh()
                    do { try await Task.sleep(nanoseconds:30_000_000_000) } catch { break }
                }
            }
        }
    }
}
