import SafariServices

final class SafariWebExtensionHandler: NSObject, NSExtensionRequestHandling {
    func beginRequest(with context: NSExtensionContext) {
        let item = context.inputItems.first as? NSExtensionItem
        let message = item?.userInfo?[SFExtensionMessageKey] as? [String:Any]
        DispatchQueue.global(qos: .utility).async {
            var ok = false
            if message?["kind"] as? String == "visit", let raw = message?["url"] as? String {
                let result = PendingVisits.send(raw)
                ok = result.saved
                if VisitStore.settings?.bool(forKey:"enabled") == true {
                    VisitStore.settings?.set(result.status, forKey:"status")
                }
            }
            let reply = NSExtensionItem()
            reply.userInfo = [SFExtensionMessageKey: ["saved":ok]]
            context.completeRequest(returningItems:[reply])
        }
    }
}
