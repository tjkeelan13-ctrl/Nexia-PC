// Installed before the site's scripts. The host only reads fixed flags from the
// top-level official page. It never receives an error message or event payload.
(() => {
    'use strict';
    if (window !== window.top ||
        (location.origin !== 'https://discord.com' && location.origin !== 'https://www.discord.com')) return;
    let flags = 2;
    window.addEventListener('error', event => {
        if (event.target instanceof HTMLScriptElement) flags |= 64;
        else if (event instanceof ErrorEvent) flags |= 128;
    }, true);
    window.addEventListener('unhandledrejection', () => { flags |= 128; });
    const interacted = event => { if (event.isTrusted) flags |= 256; };
    for (const type of ['pointerdown', 'keydown', 'touchstart'])
        window.addEventListener(type, interacted, {capture: true, passive: true});

    Object.defineProperty(window, '__nexiaDiscordBoot', { value: () => {
        const mount = document.getElementById('app-mount');
        let sampled = flags | (mount ? 4 : 0) | (mount && mount.childElementCount > 0 ? 8 : 0);
        if (typeof PerformanceObserver !== 'undefined' && PerformanceObserver.supportedEntryTypes &&
            PerformanceObserver.supportedEntryTypes.indexOf('paint') >= 0) {
            sampled |= 16;
            if (performance.getEntriesByName('first-contentful-paint', 'paint').length) sampled |= 32;
        }
        return sampled;
    }});
})()
