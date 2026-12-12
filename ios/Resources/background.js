'use strict';
function visited(tab, change) {
    if (change?.status !== 'complete' || tab?.incognito !== false ||
        typeof tab.url !== 'string' || tab.url.length > 8192) return null;
    try {
        const u = new URL(tab.url);
        if (!['http:', 'https:'].includes(u.protocol) || u.username || u.password) return null;
        return {kind: 'visit', url: u.href};
    } catch { return null; }
}
browser.tabs.onUpdated.addListener(async (_id, change, tab) => {
    const event = visited(tab, change);
    if (!event) return;
    try {
        await browser.runtime.sendNativeMessage('org.omegamalkior.SafariTwo', event);
    } catch { /* Never log the URL, even when the companion is unavailable. */ }
});
