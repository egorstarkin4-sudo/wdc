/**
 * WDC — iOS 26 Liquid Glass Interactive Specular Tracker
 * Smoothly updates --lg-mx / --lg-my on hovered glass surfaces so light glides
 * across the curved rim like Apple Liquid Glass.
 */
(function () {
  'use strict';

  const SELECTOR = [
    '.island-surface',
    '.media-widget-surface',
    '.wdc-clock-widget',
    '.folder-tile-glass',
    '.expanded-folder-view',
    '.taskbar-container',
    '.taskbar-tray-container'
  ].join(', ');

  let activeTarget = null;
  let pendingEvt = null;
  let rafId = null;

  function updateSpecular() {
    rafId = null;
    if (!activeTarget || !pendingEvt) return;
    const rect = activeTarget.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;
    const x = pendingEvt.clientX - rect.left;
    const y = pendingEvt.clientY - rect.top;
    activeTarget.style.setProperty('--lg-mx', `${x.toFixed(1)}px`);
    activeTarget.style.setProperty('--lg-my', `${y.toFixed(1)}px`);
  }

  document.addEventListener('pointermove', (e) => {
    const el = e.target && e.target.closest ? e.target.closest(SELECTOR) : null;
    if (!el) return;
    activeTarget = el;
    pendingEvt = e;
    if (!rafId) {
      rafId = requestAnimationFrame(updateSpecular);
    }
  }, { passive: true });
})();
