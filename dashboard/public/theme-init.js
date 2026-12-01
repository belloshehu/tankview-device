// Synchronous FOUC prevention script (zero inline scripts for strict CSP compatibility).
// Reads only non-sensitive theme override ("light" | "dark"); absent means follow OS ("light dark").
(function () {
  try {
    var stored = window.localStorage.getItem('tv_theme_scheme');
    var meta = document.querySelector('meta[name="color-scheme"]');
    if (meta && (stored === 'light' || stored === 'dark')) {
      meta.setAttribute('content', stored);
    }
  } catch (_e) {
    // Storage blocked or unavailable: remain on default "light dark" (follows system)
  }
})();
