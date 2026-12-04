// This read-only check returns one boolean. Only layout and hit testing are needed.
// Do not read URLs beyond origin, control values, page text, storage, or messages.
(() => {
    if (!['https://discord.com', 'https://www.discord.com'].includes(location.origin)) return false;
    const mount = document.getElementById('app-mount');
    if (!mount || innerWidth <= 0 || innerHeight <= 0) return false;
    const controls = mount.querySelectorAll(
        'input:not([type=hidden]),button,a[href],[role=button],[role=link],[role=textbox],[contenteditable=true]'
    );
    for (let i = 0; i < controls.length && i < 160; i++) {
        const control = controls[i];
        if (control.matches(':disabled,[aria-disabled=true]')) continue;
        const rect = control.getBoundingClientRect();
        const left = Math.max(0, rect.left), right = Math.min(innerWidth, rect.right);
        const top = Math.max(0, rect.top), bottom = Math.min(innerHeight, rect.bottom);
        if (right - left < 6 || bottom - top < 6) continue;
        const hit = document.elementFromPoint((left + right) / 2, (top + bottom) / 2);
        if (!hit || !control.contains(hit)) continue;
        // Hit testing excludes covered and display/visibility-hidden controls.
        // An opacity-zero element or parent can still intercept clicks.
        let visible = true;
        for (let node = control; node; node = node.parentElement) {
            if (getComputedStyle(node).opacity === '0') { visible = false; break; }
        }
        if (visible) return true;
    }
    return false;
})()
